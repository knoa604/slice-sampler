#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace look
{
    inline const juce::Colour bg      { 0xff14161a };
    inline const juce::Colour waveBg  { 0xff0f1115 };
    inline const juce::Colour accent  { 0xff4fd1c5 };
    inline const juce::Colour marker  { 0xffffb454 };
    inline const juce::Colour dim     { 0xff8a919c };

    // One colour per sample slot (A..D), used for the waveform, slice strips and grid cells.
    inline juce::Colour slot (int i)
    {
        static const juce::Colour c[4] { juce::Colour (0xff4fd1c5), juce::Colour (0xffffa94d),
                                         juce::Colour (0xffb48cff), juce::Colour (0xff7bd96b) };
        return c[i & 3];
    }

    inline juce::String slotLetter (int i)
    {
        return juce::String::charToString ((juce::juce_wchar) ('A' + (i & 3)));
    }

    inline juce::String noteName (int n)
    {
        return juce::MidiMessage::getMidiNoteName (n, true, true, 3);
    }
}
