#pragma once

#include <JuceHeader.h>

#include "ultra-shared/UI/Components/GUI_ComboBox.h"

class AudioOutput;

//-----------------------------------------------------------------------------

class GUI_AudioDeviceSelector : public juce::Component, private juce::ChangeListener
{
public:
	GUI_AudioDeviceSelector ();
	~GUI_AudioDeviceSelector () override;

	// juce::Component
	void resized () override;

	// this
	void setAudioOutput ( AudioOutput& o );
	void setCurrentOutputDevice ( const juce::String& deviceName );

private:
	AudioOutput*			output = nullptr;

	GUI_ComboBox			outputDeviceDropDown { "device" };

	juce::ScopedMessageBox	messageBox;

	// juce::ChangeListener
	void changeListenerCallback ( juce::ChangeBroadcaster* /*source*/ ) override;

	// this
	[[ nodiscard ]] juce::StringArray getOutputNames () const;

	void updateDropDown ();

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR ( GUI_AudioDeviceSelector )
};
//-----------------------------------------------------------------------------
