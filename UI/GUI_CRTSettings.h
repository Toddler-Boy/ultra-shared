#pragma once

#include <JuceHeader.h>

#include "Config/Preferences.h"
#include "ultra-shared/Config/CRTPresets.h"
#include "ultra-shared/Resources/Icons.h"
#include "ultra-shared/Resources/Strings.h"
#include "ultra-shared/UI/Components/GUI_PresetSaveDialog.h"
#include "ultra-shared/UI/Components/GUI_ViewportSmoothScroll.h"
#include "ultra-shared/Video/VIC2_Render.h"

//-----------------------------------------------------------------------------

// The CRT-settings side panel both apps share: builds its widget tree from
// UI/layouts/crt-settings.json and edits the host's overlay/tv/crt/webcam
// preferences; the owning page reacts through the hooks below

class GUI_CRTSettings final
	: public juce::Component
	, private juce::MultiTimer
{
public:
	/**
	* @param hasHDR there's also a slider for the preference screen/hdr-brightness, with the TV's
	*/
	explicit GUI_CRTSettings ( bool hasHDR = false );

	// juce::Component
	void resized () override;

	// Page hooks: push fresh settings into the CRT emulation, react to an
	// overlay/zoom change
	std::function<void ()>	onSettingsChanged;
	std::function<void ()>	onOverlayChanged;
	std::function<void ()>	onZoomChanged;

	// Page context resolving the AUTO choices: the tune's TV standard
	// ("PAL"/"NTSC") and the artwork's first-luma hint
	std::function<juce::String ()>	autoSystem;
	std::function<bool ()>			autoFirstLuma;

	// this
	[[ nodiscard ]] VIC2_Render::settings getVIC2SettingsFromPreferences () const;

	#if JUCE_MODULE_AVAILABLE_lime_CRTEmulation
		[[ nodiscard ]] lime::CRTEmulation::settings getCRTEmulationSettingsFromPreferences () const;
	#endif

	// All numbers and switches, into any struct with the names of ultraCRT::Settings
	template <typename T>
	void copyPreferencesTo ( T& set ) const
	{
		set.overlay = preferences->get<bool> ( "overlay/enabled" );
		set.overlayDaytime = int8_t ( preferences->get<int> ( "overlay/daytime" ) );
		set.overlayBezel = int8_t ( preferences->get<int> ( "overlay/bezel" ) );
		set.overlayShadow = int8_t ( preferences->get<int> ( "overlay/shadow" ) );
		set.overlayZoom = int8_t ( preferences->get<int> ( "overlay/zoom" ) );
		set.overlayDust = int8_t ( preferences->get<int> ( "overlay/dust" ) );
		set.overlayBloom = int8_t ( preferences->get<int> ( "overlay/bloom" ) );
		set.overlayChromaticAberration = int8_t ( preferences->get<int> ( "overlay/chromatic-aberration" ) );
		set.overlayGrain = int8_t ( preferences->get<int> ( "overlay/grain" ) );
		set.brightness = int8_t ( preferences->get<int> ( "tv/brightness" ) );
		set.contrast = int8_t ( preferences->get<int> ( "tv/contrast" ) );
		set.saturation = int8_t ( preferences->get<int> ( "tv/saturation" ) );
		set.tint = int8_t ( preferences->get<int> ( "tv/tint" ) );
		set.overscan = int8_t ( preferences->get<int> ( "tv/overscan" ) );
		set.crtEmulation = preferences->get<bool> ( "crt/emulation" );
		set.encJailbars = int8_t ( preferences->get<int> ( "crt/jailbars" ) );
		set.decNoise = int8_t ( preferences->get<int> ( "crt/noise" ) );
		set.decSharpening = int8_t ( preferences->get<int> ( "crt/sharpening" ) );
		set.decLumaBlur = int8_t ( preferences->get<int> ( "crt/luma-blur" ) );
		set.decChromaBlur = int8_t ( preferences->get<int> ( "crt/chroma-blur" ) );
		set.decCrosstalk = int8_t ( preferences->get<int> ( "crt/crosstalk" ) );
		set.decPALPhase = preferences->get<float> ( "crt/phase" );
		set.decHannover = int8_t ( preferences->get<int> ( "crt/hannover" ) );
		set.decRainbowing = int8_t ( preferences->get<int> ( "crt/rainbowing" ) );
		set.decPhaseError = int8_t ( preferences->get<int> ( "crt/drift" ) );
		set.crtCurve = int8_t ( preferences->get<int> ( "crt/curve" ) );
		set.crtRotation = int8_t ( preferences->get<int> ( "crt/rotation" ) );
		set.crtBleed = int8_t ( preferences->get<int> ( "crt/bleed" ) );
		set.crtBleedRed = preferences->get<YamlFile::vec2i> ( "crt/bleed-red" );
		set.crtBleedGreen = preferences->get<YamlFile::vec2i> ( "crt/bleed-green" );
		set.crtBleedBlue = preferences->get<YamlFile::vec2i> ( "crt/bleed-blue" );
		set.crtConvergence = int8_t ( preferences->get<int> ( "crt/convergence" ) );
		set.crtHwave = int8_t ( preferences->get<int> ( "crt/h-wave" ) );
		set.crtBloomExpansion = int8_t ( preferences->get<int> ( "crt/expansion" ) );
		set.crtScanlines = int8_t ( preferences->get<int> ( "crt/scanlines" ) );
		set.crtMask = int8_t ( preferences->get<int> ( "crt/mask" ) );
		set.crtPhosphorDecay = int8_t ( preferences->get<int> ( "crt/phosphor-decay" ) );
		set.crtVignette = int8_t ( preferences->get<int> ( "crt/vignette" ) );
		set.crtAdjacentExcitation = int8_t ( preferences->get<int> ( "crt/adjacent" ) );
		set.crtHalation = int8_t ( preferences->get<int> ( "crt/halation" ) );
		set.crtAmbient = int8_t ( preferences->get<int> ( "crt/ambient" ) );
		set.crtReflections = int8_t ( preferences->get<int> ( "crt/reflection" ) );
		set.webcam = preferences->get<bool> ( "webcam/enabled" );
		set.webcamBrightness = int8_t ( preferences->get<int> ( "webcam/brightness" ) );
		set.webcamContrast = int8_t ( preferences->get<int> ( "webcam/contrast" ) );
		set.webcamSaturation = int8_t ( preferences->get<int> ( "webcam/saturation" ) );
		set.webcamZoom = int8_t ( preferences->get<int> ( "webcam/zoom" ) );
	}

	// One of the files in the drop-downs, ours or one of the user's own
	struct Choice
	{
		juce::String	name;
		bool			isUser = false;
	};

	[[ nodiscard ]] Choice getOverlayChoice () const;
	[[ nodiscard ]] Choice getMaskChoice () const;

	// Re-syncs the choice highlights and the palette widget with the preferences
	void updateCRTsettingsUI ();

	void refreshCRTPickLists ();
	void refreshWebcamDevices ();

	// The plain (marker-stripped) name of the selected overlay bitmap
	[[ nodiscard ]] juce::String currentOverlayName () const;

	// Without HDR on the display its slider does nothing, so it's disabled
	void setDisplayHDR ( bool isOn );

	// The widgets by layout path, for page-side pokes (mouse-wheel zoom)
	[[ nodiscard ]] const std::unordered_map<juce::String, juce::Component*>& componentMap () const	{	return settingsComponentMap;	}

private:
	// juce::MultiTimer
	void timerCallback ( int timerID ) override;

	// this
	void connectComponents ();
	void updateDisablers ();

	// Preset support: push applied values into the live widgets, show the
	// matching preset name or "Custom" in the drop-down
	void restorePresetScopeWidgets ();
	void updatePresetDisplay ();

	// Writes the live values under the dialog's name, confirming overwrites
	// through a native message box first
	void savePresetNamed ( const juce::String& name );

	juce::SharedResourcePointer<Preferences>	preferences;
	juce::SharedResourcePointer<Icons>			icons;
	juce::SharedResourcePointer<Strings>		strings;

	const bool		hasHDR;
	bool			isDisplayHDR = false;

	juce::Viewport	settingsViewport { "viewport" };
	juce::Component	settingsContent { "content" };
	GUI_ViewportSmoothScroll	smoothScroll { settingsViewport };

	GUI_PresetSaveDialog	presetSaveDialog;
	juce::ScopedMessageBox	presetReplaceBox;

	std::unordered_map<juce::String, juce::Component*>	settingsComponentMap;

	// Item id - 1 indexes the marked name ("$DATA$/..." / "$USER$/...") of the
	// overlay and mask pick lists, the form the preferences store
	juce::StringArray	overlayMarkedNames;
	juce::StringArray	maskMarkedNames;

	// The stored crt/preset, parsed; live values are compared against it to
	// decide between its name and "Custom" in the drop-down
	juce::StringArray	presetMarkedNames;
	CRTPreset			currentPreset;

	gin::LayoutSupport	settingsLayout;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR ( GUI_CRTSettings )
};
//-----------------------------------------------------------------------------
