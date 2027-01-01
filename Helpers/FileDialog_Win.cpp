#include "ultra-shared/Helpers/FileDialog.h"

#if JUCE_WINDOWS

#include <atomic>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

#ifndef NOMINMAX
	#define NOMINMAX
#endif
#include <windows.h>

#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

// Keeps the dependencies inside this file, no build-file entries in the apps
#pragma comment ( lib, "ole32" )
#pragma comment ( lib, "shell32" )

//-----------------------------------------------------------------------------

[[ nodiscard ]] static bool succeeded ( const HRESULT result, const char* const what )
{
	if ( FAILED ( result ) )
		Z_ERR ( "File dialog, " << what << ": " << juce::String::toHexString ( int ( result ) ) );

	return SUCCEEDED ( result );
}
//-----------------------------------------------------------------------------

// All dialogs open on the same thread. With a new one for each, like in juce::FileChooser, Windows lets the second one wait for its search of
// the network when it starts on a network drive, for half a minute or longer
struct FileDialog::Impl final
{
	Impl () : thread ( [ this ]	{	run ();	} )	{}
	~Impl ();

	struct Job final
	{
		HWND		owner = nullptr;
		Request		request;
		Callback	done;
	};

	void start ( Job newJob );

	// Only the message thread
	bool	isOpen = false;

private:
	const std::shared_ptr<bool>	isAlive = std::make_shared<bool> ( true );
	const HANDLE				wakeUp = CreateEventW ( nullptr, FALSE, FALSE, nullptr );

	std::mutex			lock;
	std::optional<Job>	job;
	std::atomic<bool>	shouldStop = false;

	// Behind everything it uses
	std::thread			thread;

	void run ();
	[[ nodiscard ]] std::optional<Job> takeJob ();
	[[ nodiscard ]] static juce::Array<juce::File> show ( const Job& job );
	[[ nodiscard ]] static juce::Array<juce::File> getFiles ( IFileOpenDialog& dialog );
};
//-----------------------------------------------------------------------------

FileDialog::Impl::~Impl ()
{
	constexpr auto	retryMs = DWORD { 20 };

	shouldStop = true;
	SetEvent ( wakeUp );

	// A dialog sends messages to its owner when it closes, so they have to get through
	const HANDLE	handle = thread.native_handle ();

	while ( MsgWaitForMultipleObjects ( 1, &handle, FALSE, retryMs, QS_SENDMESSAGE ) != WAIT_OBJECT_0 )
	{
		MSG	message;
		PeekMessageW ( &message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE );

		EnumThreadWindows ( GetThreadId ( handle ), [] ( const HWND window, LPARAM )
		{
			wchar_t	name[ 16 ] = {};
			GetClassNameW ( window, name, int ( std::size ( name ) ) );

			if ( std::wstring_view ( name ) == L"#32770" )
				PostMessageW ( window, WM_CLOSE, 0, 0 );

			return TRUE;
		}, 0 );
	}

	thread.join ();
	CloseHandle ( wakeUp );
}
//-----------------------------------------------------------------------------

void FileDialog::Impl::start ( Job newJob )
{
	isOpen = true;

	{
		const std::scoped_lock	guard ( lock );
		job = std::move ( newJob );
	}

	SetEvent ( wakeUp );
}
//-----------------------------------------------------------------------------

std::optional<FileDialog::Impl::Job> FileDialog::Impl::takeJob ()
{
	const std::scoped_lock	guard ( lock );
	return std::exchange ( job, std::nullopt );
}
//-----------------------------------------------------------------------------

void FileDialog::Impl::run ()
{
	SetThreadDescription ( GetCurrentThread (), L"File dialog" );

	const auto	hasCOM = succeeded ( CoInitializeEx ( nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE ), "COM" );

	while ( ! shouldStop )
	{
		if ( const auto next = takeJob () )
		{
			juce::MessageManager::callAsync ( [ this, files = show ( *next ), done = next->done, alive = std::weak_ptr<bool> ( isAlive ) ]
			{
				if ( ! alive.lock () )
					return;

				isOpen = false;

				if ( ! files.isEmpty () )
					done ( files );
			} );

			continue;
		}

		// COM and the shell have windows here, also without a dialog
		MsgWaitForMultipleObjectsEx ( 1, &wakeUp, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE );

		for ( MSG message; PeekMessageW ( &message, nullptr, 0, 0, PM_REMOVE ); )
		{
			TranslateMessage ( &message );
			DispatchMessageW ( &message );
		}
	}

	if ( hasCOM )
		CoUninitialize ();
}
//-----------------------------------------------------------------------------

juce::Array<juce::File> FileDialog::Impl::show ( const Job& job )
{
	const auto& [ owner, request, done ] = job;

	Microsoft::WRL::ComPtr<IFileOpenDialog>	dialog;

	if ( ! succeeded ( CoCreateInstance ( CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS ( &dialog ) ), "creating it" ) )
		return {};

	auto	options = FILEOPENDIALOGOPTIONS {};

	if ( succeeded ( dialog->GetOptions ( &options ), "its options" ) )
		( void ) succeeded ( dialog->SetOptions ( options | FOS_FORCEFILESYSTEM | ( request.canBeSeveral ? FOS_ALLOWMULTISELECT : 0 ) ), "new options" );

	( void ) succeeded ( dialog->SetTitle ( request.title.toWideCharPointer () ), "the title" );

	const auto				wildcards = request.wildcards.toWideCharPointer ();
	const COMDLG_FILTERSPEC	types { wildcards, wildcards };
	( void ) succeeded ( dialog->SetFileTypes ( 1, &types ), "the types" );

	//
	// Where it starts
	//
	Microsoft::WRL::ComPtr<IShellItem>	folder;

	if ( request.folder == juce::File () || FAILED ( SHCreateItemFromParsingName ( request.folder.getFullPathName ().toWideCharPointer (), nullptr, IID_PPV_ARGS ( &folder ) ) ) )
		( void ) succeeded ( SHGetKnownFolderItem ( FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS ( &folder ) ), "the documents" );

	if ( folder )
		( void ) succeeded ( dialog->SetFolder ( folder.Get () ), "the folder" );

	const auto	result = dialog->Show ( owner );

	if ( result == HRESULT_FROM_WIN32 ( ERROR_CANCELLED ) || ! succeeded ( result, "showing it" ) )
		return {};

	return getFiles ( *dialog.Get () );
}
//-----------------------------------------------------------------------------

juce::Array<juce::File> FileDialog::Impl::getFiles ( IFileOpenDialog& dialog )
{
	Microsoft::WRL::ComPtr<IShellItemArray>	items;
	auto									numItems = DWORD {};

	if ( ! succeeded ( dialog.GetResults ( &items ), "the files" ) || ! succeeded ( items->GetCount ( &numItems ), "their number" ) )
		return {};

	juce::Array<juce::File>	files;

	for ( auto i = DWORD {}; i < numItems; ++i )
	{
		Microsoft::WRL::ComPtr<IShellItem>	item;
		PWSTR								path = nullptr;

		if ( ! succeeded ( items->GetItemAt ( i, &item ), "a file" ) || ! succeeded ( item->GetDisplayName ( SIGDN_FILESYSPATH, &path ), "a file's path" ) )
			continue;

		files.add ( juce::File ( juce::String ( path ) ) );
		CoTaskMemFree ( path );
	}

	return files;
}
//-----------------------------------------------------------------------------

FileDialog::FileDialog () = default;
FileDialog::~FileDialog () = default;
//-----------------------------------------------------------------------------

void FileDialog::open ( juce::Component& owner, const Request& request, Callback done )
{
	if ( ! impl )
		impl = std::make_unique<Impl> ();

	if ( impl->isOpen )
		return;

	const auto	peer = owner.getPeer ();

	impl->start ( { peer ? static_cast<HWND> ( peer->getNativeHandle () ) : nullptr, request, std::move ( done ) } );
}
//-----------------------------------------------------------------------------

#endif
