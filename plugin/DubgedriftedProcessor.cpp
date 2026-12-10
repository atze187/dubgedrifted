#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/Editor.h"

namespace dd {

DubgedriftedProcessor::DubgedriftedProcessor()
    : juce::AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}

void DubgedriftedProcessor::prepareToPlay(double, int) {}
void DubgedriftedProcessor::releaseResources() {}

bool DubgedriftedProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet().isDisabled();
}

void DubgedriftedProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    midi.clear();  // MIDI is accepted but not used yet
    buffer.clear();
}

void DubgedriftedProcessor::getStateInformation(juce::MemoryBlock&) {}
void DubgedriftedProcessor::setStateInformation(const void*, int) {}

juce::AudioProcessorEditor* DubgedriftedProcessor::createEditor() { return new ui::Editor(*this); }

}  // namespace dd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new dd::DubgedriftedProcessor(); }
