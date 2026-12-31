#pragma once

#include <JuceHeader.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

//-----------------------------------------------------------------------------

// The one unpacker for zip, 7z, rar, lha and tar.gz (libarchive). An entry is read into memory and its write is handed to a writer thread of its own, so
// reading the next entry overlaps writing the last. An entry larger than a chunk goes to the writer in chunks; the writer's queue is
// bounded by bytes, so a slow disk stops the reading instead of filling memory

namespace unpacker
{
	constexpr uint64_t	defaultQueueBytes = 256ull << 20;
	constexpr size_t	defaultChunkBytes = 8u << 20;

	// A file (read as libarchive needs it, never loaded whole) or an archive in memory
	struct Source
	{
		juce::File		file;
		const void*		memory = nullptr;
		size_t			memorySize = 0;
	};

	[[ nodiscard ]] Source fromFile ( const juce::File& file );
	[[ nodiscard ]] Source fromMemory ( const juce::MemoryBlock& block );

	// 0 = no limit. maxRatio: the declared size of every file against the archive's size
	struct Limits
	{
		uint64_t	maxEntryBytes = 0;
		uint64_t	maxRatio = 0;
		size_t		maxNameLength = 0;
		bool		acceptsAnyName = false;		// for a caller that never makes a file name of it
	};

	enum class NameProblem { none, encoding, length, absolute, character, outside };

	enum class Cause { none, cannotOpen, unreadable, unsafeName, tooLarge, tooMuch, cannotAllocate, cannotCreate, cannotWrite, canceled };

	struct Failure
	{
		Cause			cause = Cause::none;
		juce::String	detail;		// libarchive's text, or the path that cannot be created or written
		juce::String	entry;		// the entry's name, printable
		NameProblem		problem = NameProblem::none;

		[[ nodiscard ]] bool isFailed () const	{	return cause != Cause::none;	}
	};

	// Why an entry's name cannot become a file name below any folder; name is the raw bytes as libarchive reads them
	[[ nodiscard ]] NameProblem problemOf ( const char* name, size_t maxLength );

	// An entry's name for a message: printable ASCII as it is, every other byte as \xNN
	[[ nodiscard ]] juce::String escaped ( const char* name );

	struct Entry
	{
		juce::String	name;		// with /
		uint64_t		size = 0;
	};

	struct Listed
	{
		std::vector<Entry>	files;		// the regular files, in archive order
		Failure				failure;
	};

	// How far the reading is, in bytes of the archive; false = stop
	using Progress = std::function<bool ( uint64_t done, uint64_t total )>;

	// Every entry's header read and checked against limits: the regular files. Nothing is written
	[[ nodiscard ]] Listed list ( const Source& source, const Limits& limits, const Progress& progress = {} );

	// One piece of a file on its way to the disk, valid during the call
	struct Piece
	{
		juce::File		file;
		const uint8_t*	data = nullptr;
		size_t			size = 0;
		bool			isFirst = false;
		bool			isLast = false;
	};

	// Takes the pieces of a file in order on the writer's thread; the default writes the files
	using Sink = std::function<Failure ( const Piece& )>;

	// Where a regular file goes; none = it is not unpacked
	using Destination = std::function<std::optional<juce::File> ( const Entry& )>;

	struct Request
	{
		Source			source;
		Limits			limits;
		Destination		destination;
		Progress		progress;
		Sink			sink;
		uint64_t		queueBytes = defaultQueueBytes;
		size_t			chunkBytes = defaultChunkBytes;
	};

	// The files destination names written, each straight to its place. On a failure what was written stays: the caller removes it
	[[ nodiscard ]] Failure unpack ( const Request& request );
}
//-----------------------------------------------------------------------------
