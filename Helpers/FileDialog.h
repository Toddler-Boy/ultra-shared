#pragma once

#include <JuceHeader.h>

#include <functional>
#include <memory>

//-----------------------------------------------------------------------------

// The system's own dialog to open files. The owner's window is locked while it's open
class FileDialog final
{
public:
	FileDialog ();
	~FileDialog ();

	struct Request final
	{
		juce::String	title;
		juce::File		folder;					// Where it starts, the documents if it's gone
		juce::String	wildcards;				// "*.d64;*.d71"
		bool			canBeSeveral = false;
	};

	// Is called on the message thread, but not if the user cancels or when this is gone
	using Callback = std::function<void ( const juce::Array<juce::File>& files )>;

	// Returns at once. Does nothing while there's already one open
	void open ( juce::Component& owner, const Request& request, Callback done );

private:
	struct Impl;
	std::unique_ptr<Impl>	impl;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR ( FileDialog )
};
//-----------------------------------------------------------------------------
