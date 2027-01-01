#include "ultra-shared/Helpers/FileDialog.h"

#if ! JUCE_WINDOWS

//-----------------------------------------------------------------------------

struct FileDialog::Impl final
{
	std::unique_ptr<juce::FileChooser>	chooser;		// only while it's open
};
//-----------------------------------------------------------------------------

FileDialog::FileDialog () : impl ( std::make_unique<Impl> () )
{
}
//-----------------------------------------------------------------------------

FileDialog::~FileDialog () = default;
//-----------------------------------------------------------------------------

void FileDialog::open ( juce::Component& owner, const Request& request, Callback done )
{
	using Browser = juce::FileBrowserComponent;

	if ( impl->chooser )
		return;

	const auto	folder = request.folder.isDirectory () ? request.folder : juce::File::getSpecialLocation ( juce::File::userDocumentsDirectory );
	const auto	flags = Browser::openMode | Browser::canSelectFiles | ( request.canBeSeveral ? Browser::canSelectMultipleItems : 0 );

	impl->chooser = std::make_unique<juce::FileChooser> ( request.title, folder, request.wildcards, true, false, &owner );
	impl->chooser->launchAsync ( flags, [ this, done = std::move ( done ) ] ( const juce::FileChooser& chooser )
	{
		if ( const auto files = chooser.getResults (); ! files.isEmpty () )
			done ( files );

		// The last thing here, it deletes the chooser
		impl->chooser.reset ();
	} );
}
//-----------------------------------------------------------------------------

#endif
