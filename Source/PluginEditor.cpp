#include "PluginEditor.h"

namespace
{
    const juce::Colour bg      { 0xff17130f };
    const juce::Colour panel   { 0xff241e18 };
    const juce::Colour accent  { 0xffe8a33d };
    const juce::Colour accent2 { 0xff6cc3d5 };
    const juce::Colour good    { 0xff8fd18a };
    const juce::Colour textCol { 0xfff1e7da };
    const juce::Colour dimText { 0xff9c8f80 };
    juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
    juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
}

// ---------------- look & feel ----------------
AmpLook::AmpLook()
{
    setColour (juce::Slider::textBoxTextColourId, textCol);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, textCol);
    setColour (juce::ToggleButton::textColourId, textCol);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::TextButton::buttonColourId, panel.brighter (0.15f));
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, textCol);
    setColour (juce::TextButton::textColourOnId, bg);
}

void AmpLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                float startAngle, float endAngle, juce::Slider&)
{
    const auto b = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5.0f);
    const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float a = startAngle + pos * (endAngle - startAngle);

    // "chicken head"-ratt
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillEllipse (c.x - r * 0.8f + 2, c.y - r * 0.8f + 3, r * 1.6f, r * 1.6f);
    juce::ColourGradient grad (panel.brighter (0.5f), c.x, c.y - r, panel.darker (0.3f), c.x, c.y + r, false);
    g.setGradientFill (grad);
    g.fillEllipse (c.x - r * 0.8f, c.y - r * 0.8f, r * 1.6f, r * 1.6f);

    juce::Path arc;
    arc.addCentredArc (c.x, c.y, r * 0.95f, r * 0.95f, 0, startAngle, a, true);
    g.setColour (accent);
    g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const juce::Point<float> tip (c.x + std::sin (a) * r * 0.7f, c.y - std::cos (a) * r * 0.7f);
    g.setColour (textCol);
    g.drawLine ({ c, tip }, 3.0f);
}

// ---------------- kurvvisning ----------------
void CurveView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (bg.darker (0.3f));
    g.fillRoundedRectangle (area, 8.0f);
    const auto plot = area.reduced (34.0f, 16.0f).withTrimmedBottom (6.0f);

    const float fMin = 40.0f, fMax = 12000.0f, dbMin = -30.0f, dbMax = 15.0f;
    auto xOf = [&] (float f) { return plot.getX() + plot.getWidth() * std::log (f / fMin) / std::log (fMax / fMin); };
    auto yOf = [&] (float db) { return plot.getBottom() - plot.getHeight() * (juce::jlimit (dbMin, dbMax, db) - dbMin) / (dbMax - dbMin); };

    g.setFont (font (10.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
        g.setColour (dimText);
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    (int) xOf (f) - 15, (int) plot.getBottom() + 2, 30, 12, juce::Justification::centred);
    }
    for (float db = -30; db <= 15; db += 15)
    {
        g.setColour (juce::Colours::white.withAlpha (db == 0 ? 0.2f : 0.07f));
        g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
        g.setColour (dimText);
        g.drawText (juce::String ((int) db), (int) plot.getX() - 32, (int) yOf (db) - 6, 28, 12, juce::Justification::centredRight);
    }

    auto drawBands = [&] (const am::Bands& b, juce::Colour col, float thick)
    {
        juce::Path p;
        for (int k = 0; k < am::NB; ++k)
        {
            const float x = xOf (am::bandHz (k)), y = yOf (b[(size_t) k]);
            if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (col);
        g.strokePath (p, juce::PathStrokeType (thick));
    };
    if (proc.hasRef)   drawBands (proc.refDb, accent2, 2.0f);
    if (proc.hasOwn)   drawBands (proc.ownDb, dimText, 1.5f);
    if (proc.hasCurve)
    {
        am::Bands scaled = proc.curve;
        const float amt = proc.apvts.getRawParameterValue ("amount")->load();
        for (auto& v : scaled) v *= amt;
        drawBands (scaled, accent, 2.5f);
    }

    // teckenförklaring
    g.setFont (font (11.0f));
    int lx = (int) plot.getX() + 6;
    auto legend = [&] (juce::Colour c, const juce::String& t)
    {
        g.setColour (c); g.fillRect (lx, (int) plot.getY() + 4, 12, 3);
        g.setColour (textCol); g.drawText (t, lx + 16, (int) plot.getY() - 2, 120, 14, juce::Justification::centredLeft);
        lx += 28 + (int) (6.5f * (float) t.length());
    };
    legend (accent2, "Referens");
    legend (dimText, "Din gitarr");
    legend (accent, "Match-EQ");
    if (! proc.hasRef && ! proc.hasCurve)
    {
        g.setColour (dimText); g.setFont (font (13.0f));
        g.drawText (u8 ("Här visas referensens frekvenskurva och match-EQ:n"), getLocalBounds(), juce::Justification::centred);
    }
}

// ---------------- editor ----------------
AmpMatchEditor::Knob* AmpMatchEditor::addKnob (const char* paramId, const juce::String& name)
{
    auto* k = new Knob();
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 16);
    k->label.setText (name, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setColour (juce::Label::textColourId, dimText);
    k->label.setFont (font (12.0f, true));
    k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, k->slider);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    return k;
}

AmpMatchEditor::AmpMatchEditor (AmpMatchProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&look);

    for (int m = 0; m < am::NumModels; ++m)
    {
        auto* b = modelButtons.add (new juce::TextButton (am::modelName (m)));
        b->onClick = [this, m] { selectModel (m); };
        addAndMakeVisible (b);
    }
    ampKnobs.add (addKnob ("gain", "GAIN"));
    ampKnobs.add (addKnob ("bass", "BAS"));
    ampKnobs.add (addKnob ("mid", "MELLAN"));
    ampKnobs.add (addKnob ("treble", "DISKANT"));
    ampKnobs.add (addKnob ("presence", "PRESENCE"));
    ampKnobs.add (addKnob ("master", "MASTER"));
    ampKnobs.add (addKnob ("gate", "GATE"));
    ampKnobs.add (addKnob ("output", "UT"));
    amountKnob.reset (addKnob ("amount", u8 ("MATCH-MÄNGD")));

    cabButton.setButtonText ("Kabinett");
    matchOnButton.setButtonText ("Match-EQ på");
    matchGainButton.setButtonText (u8 ("Matcha även amp/gain"));
    cabAtt       = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "cab", cabButton);
    matchOnAtt   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "matchOn", matchOnButton);
    matchGainAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "matchGain", matchGainButton);
    for (auto* b : { &cabButton, &matchOnButton, &matchGainButton }) addAndMakeVisible (*b);

    addFilesButton.setButtonText (u8 ("Lägg till ljudfiler..."));
    clearButton.setButtonText ("Rensa");
    recordButton.setButtonText ("Spela in min gitarr");
    matchButton.setButtonText ("Matcha!");
    resetButton.setButtonText (u8 ("Nollställ EQ"));
    for (auto* b : { &addFilesButton, &clearButton, &recordButton, &matchButton, &resetButton }) addAndMakeVisible (*b);
    matchButton.setColour (juce::TextButton::buttonColourId, accent.darker (0.2f));
    matchButton.setColour (juce::TextButton::textColourOffId, bg);

    addFilesButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (u8 ("Välj ljudfiler med tonen du vill ha"), juce::File(),
                                                      "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this] (const juce::FileChooser& fc) { proc.addReferenceFiles (fc.getResults()); });
    };
    clearButton.onClick  = [this] { proc.clearReferences(); };
    recordButton.onClick = [this] { if (proc.isCapturing()) proc.stopCapture(); else proc.startCapture(); };
    matchButton.onClick  = [this] { proc.runMatch(); };
    resetButton.onClick  = [this] { proc.resetMatch(); };

    addAndMakeVisible (curveView);
    setSize (940, 640);
    startTimerHz (15);
}

AmpMatchEditor::~AmpMatchEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void AmpMatchEditor::selectModel (int m)
{
    if (auto* param = proc.apvts.getParameter ("model"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) m));
        param->endChangeGesture();
    }
}

bool AmpMatchEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a")) return true;
    return false;
}

void AmpMatchEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    juce::Array<juce::File> list;
    for (auto& f : files) list.add (juce::File (f));
    proc.addReferenceFiles (list);
    repaint();
}

void AmpMatchEditor::timerCallback()
{
    const int m = (int) proc.apvts.getRawParameterValue ("model")->load();
    if (m != shownModel)
    {
        shownModel = m;
        for (int i = 0; i < modelButtons.size(); ++i) modelButtons[i]->setToggleState (i == m, juce::dontSendNotification);
    }
    const bool busy = proc.isBusy();
    if (proc.isCapturing())
    {
        recordButton.setButtonText ("Stoppa  (" + juce::String (proc.capturedSeconds(), 0) + " / "
                                    + juce::String ((int) proc.maxCaptureSeconds()) + " s)");
        recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffc0392b));
    }
    else
    {
        recordButton.setButtonText (proc.capturedSeconds() > 0.5f ? u8 ("Spela in igen") : u8 ("Spela in min gitarr"));
        recordButton.setColour (juce::TextButton::buttonColourId, panel.brighter (0.15f));
    }
    recordButton.setEnabled (! busy);
    matchButton.setEnabled (proc.canMatch() && ! proc.isCapturing());
    addFilesButton.setEnabled (! busy);
    clearButton.setEnabled (! busy);
    curveView.repaint();
    repaint (refArea);
    repaint (statusArea);
}

void AmpMatchEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    // amp-panel
    auto ampPanel = juce::Rectangle<float> (16, 58, (float) getWidth() - 32, 196);
    juce::ColourGradient grad (panel.brighter (0.08f), 0, ampPanel.getY(), panel.darker (0.2f), 0, ampPanel.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (ampPanel, 10.0f);
    g.setColour (accent.withAlpha (0.5f));
    g.drawRoundedRectangle (ampPanel, 10.0f, 1.5f);

    g.setColour (textCol);
    g.setFont (font (26.0f, true));
    g.drawText ("AMP MATCH", 20, 14, 260, 34, juce::Justification::centredLeft);
    g.setColour (dimText);
    g.setFont (font (13.0f));
    g.drawText (u8 ("Amp-simulator som matchar din gitarr mot ljudfiler"), 230, 22, 500, 20, juce::Justification::centredLeft);

    // matchningsdel
    g.setColour (dimText);
    g.setFont (font (12.0f, true));
    g.drawText ("TONMATCHNING", 20, 266, 200, 16, juce::Justification::centredLeft);
    g.setFont (font (12.0f));
    g.drawText ("1. Referensljud", 20, 288, 200, 16, juce::Justification::centredLeft);
    g.drawText ("2. Din gitarr", 20, 470, 200, 16, juce::Justification::centredLeft);
    g.drawText ("3. Matcha", 200, 470, 200, 16, juce::Justification::centredLeft);

    // referenslista / släppyta
    g.setColour (dragOver ? accent.withAlpha (0.25f) : panel);
    g.fillRoundedRectangle (refArea.toFloat(), 8.0f);
    g.setColour (dragOver ? accent : dimText.withAlpha (0.5f));
    const float dash[] = { 5.0f, 4.0f };
    juce::Path border; border.addRoundedRectangle (refArea.toFloat().reduced (1.0f), 8.0f);
    juce::Path dashed; juce::PathStrokeType (1.2f).createDashedStroke (dashed, border, dash, 2);
    g.fillPath (dashed);

    const auto names = proc.referenceNames();
    g.setFont (font (12.5f));
    if (names.isEmpty())
    {
        g.setColour (dimText);
        g.drawFittedText (u8 ("Dra in ljudfiler hit\n(WAV, AIFF, FLAC, MP3...)\n\nBäst: inspelningar där gitarren hörs ensam"),
                          refArea.reduced (10), juce::Justification::centred, 5);
    }
    else
    {
        g.setColour (textCol);
        int y = refArea.getY() + 8;
        for (int i = 0; i < names.size() && y < refArea.getBottom() - 16; ++i, y += 18)
            g.drawText (juce::String::fromUTF8 ("\xe2\x99\xaa ") + names[i], refArea.getX() + 10, y, refArea.getWidth() - 20, 16,
                        juce::Justification::centredLeft, true);
    }

    // status + förlopp
    g.setColour (panel);
    g.fillRoundedRectangle (statusArea.toFloat(), 6.0f);
    if (proc.isBusy())
    {
        g.setColour (accent.withAlpha (0.35f));
        g.fillRoundedRectangle (statusArea.toFloat().withWidth ((float) statusArea.getWidth() * proc.progress()), 6.0f);
    }
    g.setColour (proc.hasCurve && ! proc.isBusy() ? good : textCol);
    g.setFont (font (13.0f));
    g.drawFittedText (proc.status, statusArea.reduced (10, 2), juce::Justification::centredLeft, 2);
}

void AmpMatchEditor::resized()
{
    // amp-panel
    for (int i = 0; i < modelButtons.size(); ++i) modelButtons[i]->setBounds (32 + i * 98, 72, 90, 28);
    cabButton.setBounds (340, 72, 120, 28);
    const int kw = 104, ky = 112;
    for (int i = 0; i < ampKnobs.size(); ++i)
    {
        auto* k = ampKnobs[i];
        k->label.setBounds (28 + i * kw, ky, kw, 16);
        k->slider.setBounds (28 + i * kw + 8, ky + 16, kw - 16, 116);
    }

    // matchning
    refArea = { 20, 308, 340, 112 };
    addFilesButton.setBounds (20, 428, 220, 30);
    clearButton.setBounds (248, 428, 112, 30);
    recordButton.setBounds (20, 490, 170, 36);
    matchButton.setBounds (200, 490, 160, 36);
    resetButton.setBounds (200, 532, 160, 26);
    matchGainButton.setBounds (20, 532, 175, 26);

    curveView.setBounds (380, 270, getWidth() - 380 - 140, 290);
    amountKnob->label.setBounds (getWidth() - 136, 290, 120, 16);
    amountKnob->slider.setBounds (getWidth() - 126, 308, 100, 110);
    matchOnButton.setBounds (getWidth() - 132, 430, 124, 26);

    statusArea = { 20, 576, getWidth() - 40, 48 };
}
