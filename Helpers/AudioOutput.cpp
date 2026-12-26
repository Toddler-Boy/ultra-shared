#include "ultra-shared/Helpers/AudioOutput.h"

#if JUCE_MAC
	#include <CoreAudio/CoreAudio.h>
#endif

#include <algorithm>
#include <cmath>

//-----------------------------------------------------------------------------

// Windows reports a new default as a changed device list, on Linux the sound
// server moves the stream by itself. Only the mac needs a listener
class AudioOutput::DefaultDeviceListener final
{
public:
	#if JUCE_MAC
		explicit DefaultDeviceListener ( AudioOutput& _owner )
			: owner ( _owner )
		{
			if ( const auto status = AudioObjectAddPropertyListener ( kAudioObjectSystemObject, &address, changed, &owner ); status != noErr )
				Z_WARN ( "Can't follow the default audio device: " << int ( status ) );
		}

		~DefaultDeviceListener ()
		{
			AudioObjectRemovePropertyListener ( kAudioObjectSystemObject, &address, changed, &owner );
		}

	private:
		AudioOutput&	owner;

		// Element 0 is the main element, its constant was renamed in macOS 12
		static constexpr AudioObjectPropertyAddress	address { kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, 0 };

		static OSStatus changed ( AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* const context )
		{
			static_cast<AudioOutput*> ( context )->triggerAsyncUpdate ();
			return noErr;
		}
	#else
		explicit DefaultDeviceListener ( AudioOutput& ) {}
	#endif
};
//-----------------------------------------------------------------------------

template <typename T>
[[ nodiscard ]] static T nearest ( const juce::Array<T>& values, const T wanted )
{
	const auto	it = std::ranges::min_element ( values, {}, [ wanted ] ( const T value ) { return std::abs ( value - wanted ); } );

	return it != values.end () ? *it : wanted;
}
//-----------------------------------------------------------------------------

AudioOutput::AudioOutput () = default;
//-----------------------------------------------------------------------------

AudioOutput::~AudioOutput ()
{
	stop ();

	defaultListener = nullptr;
	cancelPendingUpdate ();

	if ( type != nullptr )
		type->removeListener ( this );
}
//-----------------------------------------------------------------------------

juce::String AudioOutput::start ( juce::AudioSource& source, const double sampleRate, const int blockSize )
{
	wantedRate = sampleRate;
	wantedBlock = blockSize;
	started = true;

	player.setSource ( &source );

	const auto	error = update ();

	// The devices are known now
	sendChangeMessage ();

	return error;
}
//-----------------------------------------------------------------------------

void AudioOutput::stop ()
{
	started = false;

	close ();
	player.setSource ( nullptr );
}
//-----------------------------------------------------------------------------

void AudioOutput::chooseDevice ( const juce::String& deviceName )
{
	chosen = deviceName.isEmpty () ? juce::String ( systemDefault ) : deviceName;
	refused.clear ();
}
//-----------------------------------------------------------------------------

juce::String AudioOutput::setDevice ( const juce::String& deviceName )
{
	chooseDevice ( deviceName );

	return update ();
}
//-----------------------------------------------------------------------------

juce::StringArray AudioOutput::getDeviceNames () const
{
	return type != nullptr ? type->getDeviceNames ( false ) : juce::StringArray ();
}
//-----------------------------------------------------------------------------

int AudioOutput::getLatencyInSamples () const
{
	return device != nullptr ? device->getOutputLatencyInSamples () : 0;
}
//-----------------------------------------------------------------------------

void AudioOutput::audioDeviceListChanged ()
{
	const auto	names = type->getDeviceNames ( false );
	const auto	listChanged = names != knownNames;

	if ( listChanged )
	{
		knownNames = names;
		refused.clear ();
	}

	if ( const auto error = update (); error.isNotEmpty () )
		Z_WARN ( "Audio device: " << error );

	if ( listChanged )
		sendChangeMessage ();
}
//-----------------------------------------------------------------------------

void AudioOutput::handleAsyncUpdate ()
{
	// The new default can be a device the last scan hasn't seen yet
	type->scanForDevices ();

	audioDeviceListChanged ();
}
//-----------------------------------------------------------------------------

// The first audio system with an output device; without any device the first
// one stays, it reports when a device appears
bool AudioOutput::hasType ()
{
	if ( type != nullptr )
		return true;

	using Creator = juce::AudioIODeviceType* ( * ) ();

	static constexpr Creator	creators[]
	{
		[] { return juce::AudioIODeviceType::createAudioIODeviceType_WASAPI ( juce::WASAPIDeviceMode::shared ); },
		[] { return juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio (); },
		[] { return juce::AudioIODeviceType::createAudioIODeviceType_ALSA (); },
		[] { return juce::AudioIODeviceType::createAudioIODeviceType_JACK (); },
	};

	for ( const auto create : creators )
	{
		auto	candidate = std::unique_ptr<juce::AudioIODeviceType> ( create () );
		if ( candidate == nullptr )
			continue;

		candidate->scanForDevices ();

		const auto	hasDevices = ! candidate->getDeviceNames ( false ).isEmpty ();

		if ( hasDevices || type == nullptr )
			type = std::move ( candidate );

		if ( hasDevices )
			break;
	}

	if ( type == nullptr )
		return false;

	knownNames = type->getDeviceNames ( false );
	type->addListener ( this );
	defaultListener = std::make_unique<DefaultDeviceListener> ( *this );

	return true;
}
//-----------------------------------------------------------------------------

// By index, not by name: a device that was unplugged and came back has its old
// name, but the open one is dead
bool AudioOutput::isPlayingOn ( const int index ) const
{
	return device != nullptr && device->isOpen () && type->getIndexOfDevice ( device.get (), false ) == index;
}
//-----------------------------------------------------------------------------

// Moves the playback to the device it should be on, if it isn't there already
juce::String AudioOutput::update ()
{
	if ( ! started )
		return {};

	if ( ! hasType () )
		return "No audio system found";

	const auto	names = type->getDeviceNames ( false );

	juce::String	error;

	// The chosen device, then the system default
	for ( const auto index : { names.indexOf ( chosen ), names.isEmpty () ? -1 : type->getDefaultDeviceIndex ( false ) } )
	{
		if ( index < 0 || refused.contains ( names[ index ] ) )
			continue;

		if ( isPlayingOn ( index ) )
			return error;

		const auto	openError = open ( names[ index ] );
		if ( openError.isEmpty () )
			return error;

		refused.add ( names[ index ] );

		if ( error.isEmpty () )
			error = names[ index ] + ": " + openError;
	}

	// Nothing left to play on
	close ();

	return error;
}
//-----------------------------------------------------------------------------

juce::String AudioOutput::open ( const juce::String& name )
{
	close ();

	device.reset ( type->createDevice ( name, {} ) );
	if ( device == nullptr )
		return "The device can't be opened, another application may be using it";

	auto	error = device->getLastError ();

	if ( error.isEmpty () )
	{
		juce::BigInteger	stereo;
		stereo.setRange ( 0, 2, true );

		const auto	rate = nearest ( device->getAvailableSampleRates (), wantedRate );
		const auto	block = nearest ( device->getAvailableBufferSizes (), wantedBlock );

		error = device->open ( {}, stereo, rate, block );

		// The block sizes on offer can depend on the sample rate
		if ( const auto newBlock = nearest ( device->getAvailableBufferSizes (), wantedBlock ); error.isEmpty () && newBlock != block )
			error = device->open ( {}, stereo, rate, newBlock );
	}

	if ( error.isEmpty () )
	{
		device->start ( &player );
		error = device->getLastError ();
	}

	if ( error.isNotEmpty () )
		close ();
	else
		Z_INFO ( "Audio output: " << name );

	return error;
}
//-----------------------------------------------------------------------------

void AudioOutput::close ()
{
	if ( device == nullptr )
		return;

	device->stop ();
	device = nullptr;
}
//-----------------------------------------------------------------------------
