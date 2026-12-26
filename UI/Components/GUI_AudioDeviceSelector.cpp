#include <algorithm>
#include <array>

#include "ultra-shared/UI/Components/GUI_AudioDeviceSelector.h"

#include "ultra-shared/Helpers/AudioOutput.h"
#include "ultra-shared/Resources/Strings.h"

//-----------------------------------------------------------------------------

GUI_AudioDeviceSelector::GUI_AudioDeviceSelector ()
	: juce::Component ( "output" )
{
	// Output device drop-down
	outputDeviceDropDown.setTitle ( juce::SharedResourcePointer<Strings> ()->get ( "settings/sound_output" ) );
	outputDeviceDropDown.onChange = [ this ] { setCurrentOutputDevice ( outputDeviceDropDown.getText () ); };

	addAndMakeVisible ( outputDeviceDropDown );
}
//-----------------------------------------------------------------------------

GUI_AudioDeviceSelector::~GUI_AudioDeviceSelector ()
{
	if ( output )
		output->removeChangeListener ( this );
}
//-----------------------------------------------------------------------------

void GUI_AudioDeviceSelector::resized ()
{
	outputDeviceDropDown.setBounds ( getLocalBounds () );
}
//-----------------------------------------------------------------------------

void GUI_AudioDeviceSelector::setAudioOutput ( AudioOutput& o )
{
	if ( output )
		output->removeChangeListener ( this );

	output = &o;
	output->addChangeListener ( this );

	updateDropDown ();
}
//-----------------------------------------------------------------------------

void GUI_AudioDeviceSelector::setCurrentOutputDevice ( const juce::String& deviceName )
{
	if ( deviceName != output->getChosenDevice () )
	{
		if ( const auto error = output->setDevice ( deviceName ); error.isNotEmpty () )
			messageBox = juce::AlertWindow::showScopedAsync ( juce::MessageBoxOptions ().withIconType ( juce::MessageBoxIconType::WarningIcon )
																		  .withTitle ( "Error when trying to open audio device!" )
																		  .withMessage ( error )
																		  .withButton ( "OK", 0 ),
												   nullptr );
	}

	updateDropDown ();
}
//-----------------------------------------------------------------------------

juce::StringArray GUI_AudioDeviceSelector::getOutputNames () const
{
	auto	devs = output->getDeviceNames ();

	#if JUCE_LINUX
		// ALSA lists every plugin and route. Kept: JACK and each card's direct
		// outputs. Dropped: sound server and ALSA default (= "System default"),
		// conversions, channel splits, card-less aliases. Matched on alsa-lib's
		// fixed descriptions (the part after the card name)
		static const std::array<const char*, 7>	hidden
		{
			"Default Audio Device",
			"Direct hardware device without any conversions",
			"Hardware device with all software conversions",
			"Direct sample mixing device",
			"Direct sample snooping device",
			"USB Stream Output",
			"Open Sound System",
		};
		static const std::array<const char*, 2>	cardAliases { "IEC958 (S/PDIF) Digital Audio Output", "HDMI Audio Output" };

		for ( auto i = devs.size (); --i >= 0; )
		{
			const auto&	name = devs[ i ];
			const auto	semicolon = name.indexOf ( "; " );
			const auto	description = semicolon < 0 ? name : name.substring ( semicolon + 2 );
			const auto	is = [ & ] ( const char* s ) { return description == s; };

			if ( std::ranges::any_of ( hidden, is )
				|| description.startsWith ( "Default ALSA Output" )
				|| description.contains ( "PulseAudio" )
				|| description.contains ( "PipeWire" )
				|| description.startsWith ( "Plugin for channel" )
				|| description.startsWith ( "Rate Converter Plugin" )
				|| description.endsWith ( " speakers" )
				|| ( semicolon < 0 && std::ranges::any_of ( cardAliases, is ) ) )
				devs.remove ( i );
		}
	#endif

	// An unplugged device stays selected, it plays again once it's back
	const auto&	chosen = output->getChosenDevice ();

	if ( chosen != AudioOutput::systemDefault )
		devs.addIfNotAlreadyThere ( chosen );

	devs.sortNatural ();
	devs.insert ( 0, AudioOutput::systemDefault );

	return devs;
}
//-----------------------------------------------------------------------------

void GUI_AudioDeviceSelector::updateDropDown ()
{
	const auto	devs = getOutputNames ();

	outputDeviceDropDown.clear ( juce::dontSendNotification );
	outputDeviceDropDown.addItemList ( devs, 1 );
	outputDeviceDropDown.setSelectedId ( devs.indexOf ( output->getChosenDevice () ) + 1, juce::dontSendNotification );
}
//-----------------------------------------------------------------------------

void GUI_AudioDeviceSelector::changeListenerCallback ( juce::ChangeBroadcaster* /*source*/ )
{
	updateDropDown ();
}
//-----------------------------------------------------------------------------
