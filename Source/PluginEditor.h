#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class AmpLook : public juce::LookAndFeel_V4
{
public:
    AmpLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
};

class CurveView : public juce::Component
{
public:
    explicit CurveView (AmpMatchProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
private:
    AmpMatchProcessor& proc;
};

class AmpMatchEditor : public juce::AudioProcessorEditor,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer
{
public:
    explicit AmpMatchEditor (AmpMatchProcessor&);
    ~AmpMatchEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

private:
    void timerCallback() override;
    void selectModel (int m);

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    Knob* addKnob (const char* paramId, const juce::String& name);

    AmpMatchProcessor& proc;
    AmpLook look;

    juce::OwnedArray<juce::TextButton> modelButtons;
    juce::OwnedArray<Knob> ampKnobs;
    std::unique_ptr<Knob> amountKnob;
    juce::ToggleButton cabButton, matchOnButton, matchGainButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> cabAtt, matchOnAtt, matchGainAtt;

    juce::TextButton addFilesButton, clearButton, recordButton, matchButton, resetButton;
    std::unique_ptr<juce::FileChooser> chooser;
    CurveView curveView { proc };

    juce::Rectangle<int> refArea, statusArea;
    bool dragOver = false;
    int shownModel = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpMatchEditor)
};
