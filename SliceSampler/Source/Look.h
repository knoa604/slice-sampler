#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace look
{
    inline const juce::Colour bg      { 0xff14161a };
    inline const juce::Colour waveBg  { 0xff0f1115 };
    inline const juce::Colour accent  { 0xff4fd1c5 };
    inline const juce::Colour marker  { 0xffff7a9c };   // selection, markers, handles (coral pink - no yellow in the UI)
    inline const juce::Colour dim     { 0xff8a919c };
    inline const juce::Colour loopCol { 0xffe6ebf2 };   // the loop lane

    // Each sample has its own colour family (A greens, B purples, C blues). Slices step through the shades,
    // so every transient has a colour of its own, and the waveform fades (ombre) from one slice's colour to the next.
    inline juce::Colour sliceColour (int slot, int sliceIndex)
    {
        static const juce::Colour pal[3][4] = {
            { juce::Colour (0xff7bd96b), juce::Colour (0xff45d6a0), juce::Colour (0xff9be08a), juce::Colour (0xff3fc7b8) },
            { juce::Colour (0xffb48cff), juce::Colour (0xffd68cff), juce::Colour (0xff8f7bff), juce::Colour (0xffe58cd6) },
            { juce::Colour (0xff5aa9ff), juce::Colour (0xff4fd1ff), juce::Colour (0xff7a8cff), juce::Colour (0xff3f8fe0) } };
        return pal[juce::jlimit (0, 2, slot)][((sliceIndex % 4) + 4) % 4];
    }

    // The sample's own colour (slot buttons, lane labels, keyboard tint).
    inline juce::Colour slot (int i) { return sliceColour (i, 0); }

    inline juce::String slotLetter (int i)
    {
        return juce::String::charToString ((juce::juce_wchar) ('A' + juce::jlimit (0, 2, i)));
    }

    inline juce::String noteName (int n)
    {
        return juce::MidiMessage::getMidiNoteName (n, true, true, 3);
    }
}
