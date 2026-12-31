#include "ultra-shared/UI/Components/GUI_VolumeSlider.h"

#include <array>

#include "ultra-shared/UI/UI_Helpers.h"
#include "Helpers/Messages.h"

//-----------------------------------------------------------------------------

GUI_VolumeSlider::GUI_VolumeSlider ( const juce::String& section )
	: settingSection ( section )
	, volumeKey ( section + "/volume" )
	, muteKey ( section + "/mute" )
{
	// At the left, so the loudspeaker stands still when its waves change
	mute.placement = juce::RectanglePlacement::yMid;
	mute.onClick = [ this ]	{	toggleMute ();	};

	slider.setName ( "slider" );
	slider.setScrollWheelEnabled ( false );
	slider.setRange ( 0.0, 100.0, 1.0 );
	slider.setDoubleClickReturnValue ( true, double ( preferences->getDefault<int> ( volumeKey ) ) );
	slider.onDragStart = [ this ]	{	volumeBeforeDrag = preferences->get<int> ( volumeKey );	};
	slider.onValueChange = [ this ]	{	sliderMoved ();	};

	addAndMakeVisible ( mute );
	addAndMakeVisible ( slider );

	restorePreference ();
}
//-----------------------------------------------------------------------------

void GUI_VolumeSlider::resized ()
{
	UI::setLayout ( layout, {	"UI/layouts/constants.json",
							"UI/layouts/components/volume-slider.json" } );
}
//-----------------------------------------------------------------------------

void GUI_VolumeSlider::restorePreference ()
{
	constexpr auto	loudness = std::array { "low", "medium", "high" };

	const auto	isMuted = preferences->get<bool> ( muteKey );

	slider.setValue ( isMuted ? 0.0 : double ( preferences->get<int> ( volumeKey ) ), juce::dontSendNotification );

	mute.svgNames.set ( 0, juce::String ( "volume/" ) + ( isMuted ? "mute" : loudness[ size_t ( slider.getValue () ) * loudness.size () / 101 ] ) );
	mute.setTooltip ( isMuted ? "volume/unmute" : "volume/mute" );
	mute.repaint ();
}
//-----------------------------------------------------------------------------

void GUI_VolumeSlider::toggleMute ()
{
	preferences->set ( muteKey, ! preferences->get<bool> ( muteKey ) );
	restorePreference ();

	msg::SettingChanged { settingSection, "mute" }.send ();
}
//-----------------------------------------------------------------------------

// All the way down mutes, and the loudspeaker brings back the volume from before
void GUI_VolumeSlider::sliderMoved ()
{
	const auto	volume = int ( slider.getValue () );

	preferences->set ( muteKey, volume == 0 );
	preferences->set ( volumeKey, volume == 0 ? volumeBeforeDrag : volume );
	restorePreference ();

	msg::SettingChanged { settingSection, "volume" }.send ();
}
//-----------------------------------------------------------------------------
