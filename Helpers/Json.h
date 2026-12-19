#pragma once

#include <JuceHeader.h>

#include "ultra-shared/Helpers/FileUtils.h"

//-----------------------------------------------------------------------------

namespace json
{
	// Trimmed items; anything but an array gives an empty list
	[[ nodiscard ]] inline juce::StringArray toStrings ( const juce::var& v )
	{
		juce::StringArray	list;

		if ( const auto* items = v.getArray () )
			for ( const auto& item : *items )
				list.add ( item.toString ().trim () );

		return list;
	}

	[[ nodiscard ]] inline juce::var toVar ( const juce::StringArray& list )
	{
		juce::Array<juce::var>	items;

		for ( const auto& s : list )
			items.add ( s );

		return items;
	}

	// LF lines, numbers with six decimals at most, trailing zeros dropped: 9.8, where JUCE's own choice gives 9.800000000000001
	[[ nodiscard ]] inline juce::String toText ( const juce::var& v )
	{
		return juce::JSON::toString ( v, juce::JSON::FormatOptions ().withMaxDecimalPlaces ( 6 ) ).replace ( "\r\n", "\n" );
	}

	// Crash-safe: the old file stays until the new one is complete
	[[ nodiscard ]] inline bool write ( const juce::File& f, const juce::var& v )
	{
		return f.getParentDirectory ().createDirectory () && fileutils::replaceFile ( f, toText ( v ) + "\n" );
	}
}
//-----------------------------------------------------------------------------
