#include "ultra-shared/Helpers/Unpacker.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <new>

#include <archive.h>
#include <archive_entry.h>

//-----------------------------------------------------------------------------

namespace
{
	using Reader = std::unique_ptr<struct archive, decltype ( &archive_read_free )>;

	constexpr int	readBlockBytes = 1 << 20;

	[[ nodiscard ]] juce::String textOf ( struct archive* a )
	{
		const auto*	text = archive_error_string ( a );
		return text != nullptr ? juce::String::fromUTF8 ( text ) : juce::String ( "short read" );
	}

	[[ nodiscard ]] uint64_t sourceBytes ( const unpacker::Source& source )
	{
		return source.memory != nullptr ? uint64_t ( source.memorySize ) : uint64_t ( source.file.getSize () );
	}

	// Zip (Zip64 too), 7z, rar, lha and tar.gz through libarchive
	[[ nodiscard ]] Reader openArchive ( const unpacker::Source& source, unpacker::Failure& failure )
	{
		Reader	a ( archive_read_new (), &archive_read_free );
		archive_read_support_format_zip ( a.get () );
		archive_read_support_format_7zip ( a.get () );
		archive_read_support_format_rar ( a.get () );
		archive_read_support_format_rar5 ( a.get () );
		archive_read_support_format_lha ( a.get () );
		archive_read_support_format_tar ( a.get () );
		archive_read_support_filter_gzip ( a.get () );

		const auto	result = source.memory != nullptr ? archive_read_open_memory ( a.get (), source.memory, source.memorySize )
#if JUCE_WINDOWS
														: archive_read_open_filename_w ( a.get (), source.file.getFullPathName ().toWideCharPointer (), readBlockBytes );
#else
														: archive_read_open_filename ( a.get (), source.file.getFullPathName ().toRawUTF8 (), readBlockBytes );
#endif

		if ( result == ARCHIVE_OK )
			return a;

		failure = { unpacker::Cause::cannotOpen, textOf ( a.get () ) };
		return Reader ( nullptr, &archive_read_free );
	}

	// A warning is only about the entry's name or date, its bytes are fine
	[[ nodiscard ]] int readNextHeader ( struct archive* a, archive_entry*& e, const unpacker::Limits& limits )
	{
		const auto	result = archive_read_next_header ( a, &e );
		return result == ARCHIVE_WARN && limits.acceptsAnyName ? ARCHIVE_OK : result;
	}

	struct Header
	{
		unpacker::Entry		entry;
		unpacker::Failure	failure;
		bool				isSized = false;
	};

	// The checked header of a regular file; failure's cause none with an empty name for any other kind of entry
	[[ nodiscard ]] Header headerOf ( archive_entry* e, const unpacker::Limits& limits )
	{
		Header	out;

		if ( archive_entry_filetype ( e ) != AE_IFREG )
			return out;

		const auto*	name = archive_entry_pathname_utf8 ( e );
		const auto	problem = unpacker::problemOf ( name, limits.maxNameLength );

		if ( problem != unpacker::NameProblem::none && ! limits.acceptsAnyName )
		{
			out.failure = { unpacker::Cause::unsafeName, {}, unpacker::escaped ( name ), problem };
			return out;
		}

		out.isSized = archive_entry_size_is_set ( e ) != 0;
		out.entry = { problem == unpacker::NameProblem::encoding ? unpacker::escaped ( archive_entry_pathname ( e ) ) : juce::String::fromUTF8 ( name ), out.isSized ? uint64_t ( std::max<la_int64_t> ( archive_entry_size ( e ), 0 ) ) : uint64_t { 0 } };

		if ( limits.maxEntryBytes > 0 && out.entry.size > limits.maxEntryBytes )
			out.failure = { unpacker::Cause::tooLarge, {}, unpacker::escaped ( name ) };

		return out;
	}

	// The writer's thread: takes the jobs in order; the bytes queued, in flight included, stay under limit
	class Writer final : private juce::Thread
	{
	public:
		Writer ( const unpacker::Sink& sink, const uint64_t limit ) : juce::Thread ( "Unpacker writer" ), sink ( sink ), limit ( limit )
		{
			startThread ( juce::Thread::Priority::low );
		}

		~Writer () override
		{
			abandon ();
			stopThread ( -1 );
		}

		struct Job
		{
			juce::File					file;
			std::unique_ptr<uint8_t[]>	data;
			size_t						size = 0;
			bool						isFirst = false;
			bool						isLast = false;
		};

		// Waits until bytes more fit in the queue; false: a write failed
		[[ nodiscard ]] bool waitForRoom ( const size_t bytes )
		{
			std::unique_lock	held ( lock );
			changed.wait ( held, [ & ] { return failure.isFailed () || queued == 0 || queued + bytes <= limit; } );
			return ! failure.isFailed ();
		}

		void push ( Job job )
		{
			const std::scoped_lock	held ( lock );
			queued += job.size;
			jobs.push_back ( std::move ( job ) );
			changed.notify_all ();
		}

		[[ nodiscard ]] unpacker::Failure failed () const
		{
			const std::scoped_lock	held ( lock );
			return failure;
		}

		// Every queued job written, the thread joined
		[[ nodiscard ]] unpacker::Failure finish ()
		{
			{
				const std::scoped_lock	held ( lock );
				isClosing = true;
				changed.notify_all ();
			}

			stopThread ( -1 );
			return failed ();
		}

		void abandon ()
		{
			const std::scoped_lock	held ( lock );

			for ( const auto& job : jobs )
				queued -= job.size;

			jobs.clear ();
			isClosing = true;
			changed.notify_all ();
		}

	private:
		void run () override
		{
			for ( ;; )
			{
				Job	job;

				{
					std::unique_lock	held ( lock );
					changed.wait ( held, [ & ] { return ! jobs.empty () || isClosing; } );

					if ( jobs.empty () )
						return;

					job = std::move ( jobs.front () );
					jobs.pop_front ();
				}

				if ( const auto isBroken = failed ().isFailed (); ! isBroken )
					if ( const auto result = sink ( { job.file, job.data.get (), job.size, job.isFirst, job.isLast } ); result.isFailed () )
					{
						const std::scoped_lock	held ( lock );
						failure = result;
					}

				const std::scoped_lock	held ( lock );
				queued -= job.size;
				changed.notify_all ();
			}
		}

		const unpacker::Sink&		sink;
		const uint64_t				limit;
		mutable std::mutex			lock;
		std::condition_variable		changed;
		std::deque<Job>				jobs;
		uint64_t					queued = 0;
		bool						isClosing = false;
		unpacker::Failure			failure;
	};

	// The files as they are written when no sink is given: replaced, their folders created
	class FileSink
	{
	public:
		[[ nodiscard ]] unpacker::Failure operator() ( const unpacker::Piece& piece )
		{
			if ( piece.isFirst )
			{
				stream.reset ();
				( void ) piece.file.deleteFile ();

				if ( const auto folder = piece.file.getParentDirectory (); folder != lastFolder )
				{
					if ( ! folder.createDirectory () )
						return { unpacker::Cause::cannotCreate, folder.getFullPathName () };

					lastFolder = folder;
				}

				stream = std::make_unique<juce::FileOutputStream> ( piece.file );

				if ( ! stream->openedOk () )
				{
					stream.reset ();
					return { unpacker::Cause::cannotWrite, piece.file.getFullPathName () };
				}
			}

			if ( stream == nullptr || ( piece.size > 0 && ! stream->write ( piece.data, piece.size ) ) )
			{
				stream.reset ();
				return { unpacker::Cause::cannotWrite, piece.file.getFullPathName () };
			}

			if ( piece.isLast )
			{
				stream->flush ();
				const auto	isWritten = stream->getStatus ().wasOk ();
				stream.reset ();

				if ( ! isWritten )
					return { unpacker::Cause::cannotWrite, piece.file.getFullPathName () };
			}

			return {};
		}

	private:
		std::unique_ptr<juce::FileOutputStream>	stream;
		juce::File								lastFolder;
	};

	// The bytes of the current entry read in full into buffer; false with failure when the archive cannot give them
	[[ nodiscard ]] bool readFully ( struct archive* a, uint8_t* buffer, const size_t want, size_t& got, unpacker::Failure& failure )
	{
		got = 0;

		while ( got < want )
		{
			const auto	n = archive_read_data ( a, buffer + got, want - got );

			if ( n < 0 )
			{
				failure = { unpacker::Cause::unreadable, textOf ( a ) };
				return false;
			}

			if ( n == 0 )
				break;

			got += size_t ( n );
		}

		return true;
	}
}
//-----------------------------------------------------------------------------

unpacker::Source unpacker::fromFile ( const juce::File& file )
{
	Source	out;
	out.file = file;
	return out;
}
//-----------------------------------------------------------------------------

unpacker::Source unpacker::fromMemory ( const juce::MemoryBlock& block )
{
	Source	out;
	out.memory = block.getData ();
	out.memorySize = block.getSize ();
	return out;
}
//-----------------------------------------------------------------------------

unpacker::NameProblem unpacker::problemOf ( const char* name, const size_t maxLength )
{
	if ( name == nullptr || ! juce::CharPointer_UTF8::isValidString ( name, int ( std::strlen ( name ) ) ) )
		return NameProblem::encoding;

	const auto	text = juce::String::fromUTF8 ( name );

	if ( text.isEmpty () || ( maxLength > 0 && size_t ( text.length () ) > maxLength ) )
		return NameProblem::length;

	if ( juce::File::isAbsolutePath ( text ) )
		return NameProblem::absolute;

	for ( const auto c : text )
		if ( c < 32 || c == 127 )
			return NameProblem::character;

	for ( const auto& part : juce::StringArray::fromTokens ( text, "/\\", "" ) )
	{
		if ( part == ".." )
			return NameProblem::outside;

		// Windows' own set: createLegalFileName also drops # @ , ; ^, which mod files have
		if ( part.containsAnyOf ( "<>:\"|?*" ) )
			return NameProblem::character;
	}

	const auto	root = juce::File::getSpecialLocation ( juce::File::tempDirectory );
	return root.getChildFile ( text ).isAChildOf ( root ) ? NameProblem::none : NameProblem::outside;
}
//-----------------------------------------------------------------------------

juce::String unpacker::escaped ( const char* name )
{
	if ( name == nullptr )
		return "?";

	juce::String	out;

	for ( const auto* c = reinterpret_cast<const unsigned char*> ( name ); *c != 0; ++c )
		out += *c >= 32 && *c < 127 ? juce::String::charToString ( juce::juce_wchar ( *c ) ) : "\\x" + juce::String::toHexString ( int ( *c ) ).paddedLeft ( '0', 2 );

	return out;
}
//-----------------------------------------------------------------------------

unpacker::Listed unpacker::list ( const Source& source, const Limits& limits, const Progress& progress )
{
	Listed	out;
	const auto	a = openArchive ( source, out.failure );

	if ( a == nullptr )
		return out;

	const auto		total = sourceBytes ( source );
	uint64_t		declared = 0;
	archive_entry*	e = nullptr;
	int				res = ARCHIVE_OK;

	while ( ( res = readNextHeader ( a.get (), e, limits ) ) == ARCHIVE_OK )
	{
		const auto	header = headerOf ( e, limits );

		if ( header.failure.isFailed () )
		{
			out.failure = header.failure;
			return out;
		}

		if ( header.entry.name.isEmpty () )
			continue;

		declared += header.entry.size;
		out.files.push_back ( header.entry );

		if ( progress && ! progress ( uint64_t ( archive_filter_bytes ( a.get (), -1 ) ), total ) )
		{
			out.failure = { Cause::canceled };
			return out;
		}
	}

	if ( res != ARCHIVE_EOF )
		out.failure = { Cause::unreadable, textOf ( a.get () ) };
	else if ( limits.maxRatio > 0 && declared > total * limits.maxRatio )
		out.failure = { Cause::tooMuch, juce::String ( declared ) };

	return out;
}
//-----------------------------------------------------------------------------

unpacker::Failure unpacker::unpack ( const Request& request )
{
	Failure		failure;
	const auto	a = openArchive ( request.source, failure );

	if ( a == nullptr )
		return failure;

	FileSink	files;
	const Sink	sink = request.sink ? request.sink : Sink ( [ &files ] ( const Piece& piece ) { return files ( piece ); } );
	Writer		writer ( sink, request.queueBytes );
	const auto	total = sourceBytes ( request.source );
	const auto	chunk = std::max<size_t> ( request.chunkBytes, 1 );

	archive_entry*	e = nullptr;
	int				res = ARCHIVE_OK;

	while ( ( res = readNextHeader ( a.get (), e, request.limits ) ) == ARCHIVE_OK )
	{
		const auto	header = headerOf ( e, request.limits );

		if ( header.failure.isFailed () )
		{
			writer.abandon ();
			return header.failure;
		}

		if ( header.entry.name.isEmpty () )
			continue;

		const auto	destination = request.destination ( header.entry );

		if ( ! destination )
			continue;

		auto	remaining = header.entry.size;
		auto	isFirst = true;

		for ( bool isLast = false; ! isLast; )
		{
			const auto	want = header.isSized ? size_t ( std::min<uint64_t> ( remaining, chunk ) ) : chunk;

			if ( ! writer.waitForRoom ( want ) )
				return writer.failed ();

			Writer::Job	job;
			job.file = *destination;
			job.data.reset ( want > 0 ? new ( std::nothrow ) uint8_t[ want ] : nullptr );

			if ( want > 0 && job.data == nullptr )
			{
				writer.abandon ();
				return { Cause::cannotAllocate, juce::String ( uint64_t ( want ) ), header.entry.name };
			}

			if ( ! readFully ( a.get (), job.data.get (), want, job.size, failure ) )
			{
				writer.abandon ();
				failure.entry = header.entry.name;
				return failure;
			}

			if ( header.isSized && job.size != want )
			{
				writer.abandon ();
				return { Cause::unreadable, "short read", header.entry.name };
			}

			isLast = header.isSized ? remaining - job.size == 0 : job.size < want;
			remaining -= std::min<uint64_t> ( remaining, job.size );
			job.isFirst = isFirst;
			job.isLast = isLast;
			isFirst = false;
			writer.push ( std::move ( job ) );

			if ( request.progress && ! request.progress ( uint64_t ( archive_filter_bytes ( a.get (), -1 ) ), total ) )
			{
				writer.abandon ();
				return { Cause::canceled };
			}
		}
	}

	if ( res != ARCHIVE_EOF )
	{
		writer.abandon ();
		return { Cause::unreadable, textOf ( a.get () ) };
	}

	return writer.finish ();
}
//-----------------------------------------------------------------------------
