#pragma once

#include <juce_core/juce_core.h>
#include <type_traits>

namespace sl
{

/** A value of a JSON object read back: obj[key] as T, or `fallback` when the object hasn't got it (a file from an older
    Hedron, or one written by hand). */
template <typename T>
T getOr (const juce::var& obj, const char* key, T fallback)
{
    auto v = obj.getProperty (key, juce::var());
    if (v.isVoid()) return fallback;
    if constexpr (std::is_same_v<T, bool>)  return (bool) v;
    else if constexpr (std::is_same_v<T, int>) return (int) v;
    else if constexpr (std::is_same_v<T, float>) return (float) (double) v;
    else if constexpr (std::is_same_v<T, double>) return (double) v;
    else return T (v.toString());
}

} // namespace sl
