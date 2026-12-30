#pragma once

#include <JuceHeader.h>

#include <thread>

//-----------------------------------------------------------------------------

// Plays an audio source on the chosen output device, or on whatever the system
// uses by default. Follows devices coming and going: a missing chosen device is
// replaced by the default until it returns. Broadcasts when the device list
// changed. Message thread only.
// In place of juce::AudioDeviceManager, which waits for the system's MIDI
// service at startup and doesn't follow the default device
class AudioOutput final
	: public juce::ChangeBroadcaster
	, private juce::AudioIODeviceType::Listener
	, private juce::AsyncUpdater
{
public:
	static constexpr auto	systemDefault = "System default";

	AudioOutput ();
	~AudioOutput () override;

	// Opens the chosen device, the system default without a choice. The rate and block
	// size are wishes, the device gets the nearest it supports. On Windows it opens in the
	// background, that takes a third of a second
	void start ( juce::AudioSource& source, double sampleRate, int blockSize );
	void stop ();

	// An empty name is the system default; opened by start () or setDevice ()
	void chooseDevice ( const juce::String& deviceName );

	// Chooses and opens. Returns the error, empty = all good
	[[ nodiscard ]] juce::String setDevice ( const juce::String& deviceName );

	// The chosen device, also while it is missing
	[[ nodiscard ]] const juce::String& getChosenDevice () const	{	return chosen;	}

	// Empty before start (), listing them takes a while
	[[ nodiscard ]] juce::StringArray getDeviceNames () const;

	// All 0 without a device
	[[ nodiscard ]] int getLatencyInSamples () const;
	[[ nodiscard ]] int getBlockSize () const;
	[[ nodiscard ]] double getSampleRate () const;

private:
	class DefaultDeviceListener;

	std::unique_ptr<juce::AudioIODeviceType>	type;
	std::unique_ptr<juce::AudioIODevice>		device;
	std::unique_ptr<DefaultDeviceListener>		defaultListener;
	juce::AudioSourcePlayer						player;

	juce::String		chosen { systemDefault };
	juce::StringArray	knownNames;

	// Refused to open, not tried again until the device list changes
	juce::StringArray	refused;

	double	wantedRate = 0.0;
	int		wantedBlock = 0;
	bool	started = false;

	// The first opening. The thread hands its device over through opened
	std::thread								opener;
	std::unique_ptr<juce::AudioIODevice>	opened;

	[[ nodiscard ]] bool isOpening () const		{	return opener.joinable ();	}
	void openInBackground ();
	void finishOpening ();

	// juce::AudioIODeviceType::Listener
	void audioDeviceListChanged () override;

	// juce::AsyncUpdater: the background opening is done, or the system default changed
	void handleAsyncUpdate () override;

	[[ nodiscard ]] bool hasType ();
	[[ nodiscard ]] bool isPlayingOn ( int index ) const;
	[[ nodiscard ]] juce::String update ();
	void updateAndLog ();
	[[ nodiscard ]] juce::String open ( const juce::String& name );
	void close ();

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR ( AudioOutput )
};
//-----------------------------------------------------------------------------
