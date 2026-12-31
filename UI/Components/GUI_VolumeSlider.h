#pragma once

#include <JuceHeader.h>

#include "ultra-shared/UI/Components/GUI_Slider.h"
#include "ultra-shared/UI/Components/GUI_SVG_Button.h"

#include "Config/Preferences.h"

//-----------------------------------------------------------------------------

// A volume with a loudspeaker that mutes it, for the preferences "volume" (0 to 100) and "mute" of a section.
// The app has the icons volume/mute, low, medium and high, and the texts volume/mute_tip and unmute_tip
class GUI_VolumeSlider final : public juce::Component
{
public:
	GUI_VolumeSlider ( const juce::String& section );

	// juce::Component
	void resized () override;

	// this
	void restorePreference ();

private:
	gin::LayoutSupport	layout { *this };

	juce::SharedResourcePointer<Preferences>	preferences;

	juce::String	settingSection;
	juce::String	volumeKey;
	juce::String	muteKey;

	GUI_SVG_Button	mute { "mute", juce::String ( "volume/high" ) };
	GUI_Slider		slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };

	int		volumeBeforeDrag = 0;

	void toggleMute ();
	void sliderMoved ();

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR ( GUI_VolumeSlider )
};
//-----------------------------------------------------------------------------
