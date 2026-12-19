#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

//-----------------------------------------------------------------------------

namespace math
{
	// Equal but for the float's own rounding: within its smallest step near zero, else within its precision of the larger one
	template <typename T>
	[[ nodiscard ]] constexpr bool isNearly ( const T a, const T b )
	{
		const auto	difference = std::abs ( a - b );
		return a == b || difference <= std::numeric_limits<T>::min () || difference <= std::numeric_limits<T>::epsilon () * std::max ( std::abs ( a ), std::abs ( b ) );
	}
}
//-----------------------------------------------------------------------------
