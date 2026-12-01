#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    juce::String bandsToString (const am::Bands& b)
    {
        juce::StringArray s;
        for (float v : b) s.add (juce::String (v, 2));
        return s.joinIntoString (",");
    }
    bool stringToBands (const juce::String& str, am::Bands& b)
    {
        juce::StringArray s; s.addTokens (str, ",", {});
        if (s.size() != am::NB) return false;
        for (int i = 0; i < am::NB; ++i) b[(size_t) i] = s[i].getFloatValue();
        return true;
    }
    juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
}

AmpMatchProcessor::AmpMatchProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Gitarr", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Ut",     juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    formats.registerBasicFormats();
    pModel = apvts.getRawParameterValue ("model");       pGain = apvts.getRawParameterValue ("gain");
    pBass = apvts.getRawParameterValue ("bass");         pMid = apvts.getRawParameterValue ("mid");
    pTreble = apvts.getRawParameterValue ("treble");     pPresence = apvts.getRawParameterValue ("presence");
    pMaster = apvts.getRawParameterValue ("master");     pGate = apvts.getRawParameterValue ("gate");
    pCab = apvts.getRawParameterValue ("cab");           pMatchOn = apvts.getRawParameterValue ("matchOn");
    pAmount = apvts.getRawParameterValue ("amount");     pMatchGain = apvts.getRawParameterValue ("matchGain");
    pOutput = apvts.getRawParameterValue ("output");
    status = u8 ("Lägg till referensfiler och spela in din gitarr.");
    startTimerHz (10);
}

AmpMatchProcessor::~AmpMatchProcessor()
{
    *alive = false;
    stopTimer();
    pool.removeAllJobs (true, 15000);
}

juce::AudioProcessorValueTreeState::ParameterLayout AmpMatchProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto dB = AudioParameterFloatAttributes().withLabel ("dB");
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "model", 1 }, "Amp", StringArray { "Clean", "Crunch", "Lead" }, 1));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Gain", NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bass", 1 }, "Bas", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, dB));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "mid", 1 }, "Mellan", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, dB));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "treble", 1 }, "Diskant", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, dB));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "presence", 1 }, "Presence", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, dB));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "master", 1 }, "Master", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, dB));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gate", 1 }, "Noise gate", NormalisableRange<float> (-90.0f, -30.0f, 0.5f), -70.0f, dB));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "cab", 1 }, "Kabinett", true));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "matchOn", 1 }, "Match-EQ", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "amount", 1 }, u8 ("Match-mängd"), NormalisableRange<float> (0.0f, 1.0f), 1.0f));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "matchGain", 1 }, "Matcha gain", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Ut", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, dB));
    return l;
}

bool AmpMatchProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void AmpMatchProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (std::abs (sampleRate - sr) > 1.0) capturedDI.clear();      // inspelningen gäller bara samma samplerate
    sr = sampleRate;
    maxBlock = std::max (samplesPerBlock, 64);
    monoIn.assign ((size_t) maxBlock, 0.0f);
    wet.assign ((size_t) maxBlock, 0.0f);
    firOut.assign ((size_t) maxBlock, 0.0f);
    amp.prepare (sr);
    captureBuf.assign ((size_t) (kMaxCaptureSec * sr), 0.0f);
    captureSr = sr;
    designFirNow (true);
    fir.reset();
}

void AmpMatchProcessor::designFirNow (bool direct)
{
    const int L = sr > 60000.0 ? 2048 : 1024;
    std::vector<float> taps;
    if (hasCurve) taps = am::designMinPhase (curve, pAmount->load(), (float) sr, L);
    else { taps.assign ((size_t) L, 0.0f); taps[0] = 1.0f; }
    curveActive = hasCurve;
    if (direct) { fir.setTaps (taps); return; }
    const juce::SpinLock::ScopedLockType lock (tapsLock);
    pendingTaps = std::move (taps);
    tapsPending = true;
}

void AmpMatchProcessor::timerCallback()
{
    const bool c = capturing.load();
    if (wasCapturing && ! c) finalizeCapture();          // stoppade automatiskt (bufferten full)
    wasCapturing = c;

    const float amount = pAmount->load();
    if (firDirty || std::abs (amount - lastAmount) > 0.001f)
    {
        firDirty = false; lastAmount = amount;
        designFirNow (false);
    }
}

void AmpMatchProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
    const int total = buffer.getNumSamples();

    am::AmpParams ap;
    ap.model = juce::jlimit (0, am::NumModels - 1, (int) pModel->load());
    ap.gain = pGain->load(); ap.bass = pBass->load(); ap.mid = pMid->load();
    ap.treble = pTreble->load(); ap.presence = pPresence->load(); ap.masterDb = pMaster->load();
    ap.gateDb = pGate->load(); ap.cab = pCab->load() > 0.5f;
    amp.setParams (ap);

    if (tapsPending.load())
    {
        const juce::SpinLock::ScopedTryLockType lock (tapsLock);
        if (lock.isLocked()) { fir.setTaps (pendingTaps); tapsPending = false; }
    }

    const float mixTarget = (pMatchOn->load() > 0.5f && curveActive.load()) ? 1.0f : 0.0f;
    const float outTarget = juce::Decibels::decibelsToGain (pOutput->load());

    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = std::min (maxBlock, total - start);
        std::fill (monoIn.begin(), monoIn.begin() + n, 0.0f);
        for (int ch = 0; ch < numIn; ++ch)
        {
            const float* src = buffer.getReadPointer (ch, start);
            for (int i = 0; i < n; ++i) monoIn[(size_t) i] += src[i];
        }
        if (numIn > 1) for (int i = 0; i < n; ++i) monoIn[(size_t) i] /= (float) numIn;

        if (capturing.load())
        {
            const int pos = capturePos.load();
            const int room = (int) captureBuf.size() - pos;
            const int m = std::min (n, room);
            if (m > 0) std::copy (monoIn.begin(), monoIn.begin() + m, captureBuf.begin() + pos);
            capturePos = pos + std::max (m, 0);
            if (m < n) capturing = false;                     // fullt -> stoppa automatiskt
        }

        amp.process (monoIn.data(), wet.data(), n);
        fir.process (wet.data(), firOut.data(), n);

        for (int i = 0; i < n; ++i)
        {
            matchMix += (mixTarget - matchMix) * 0.002f;
            outGain  += (outTarget - outGain) * 0.002f;
            const float y = (wet[(size_t) i] + matchMix * (firOut[(size_t) i] - wet[(size_t) i])) * outGain;
            wet[(size_t) i] = y;
        }
        for (int ch = 0; ch < numOut; ++ch) buffer.copyFrom (ch, start, wet.data(), n);
    }
}

// ---------------- tonmatchning ----------------

void AmpMatchProcessor::addReferenceFiles (const juce::Array<juce::File>& files)
{
    if (files.isEmpty() || busy.load()) return;
    busy = true; progressValue = 0.0f;
    status = u8 ("Analyserar ") + juce::String (files.size()) + " fil(er)...";
    auto aliveFlag = alive;

    pool.addJob ([this, files, aliveFlag]
    {
        std::vector<Ref> added;
        juce::StringArray failed;
        int idx = 0;
        for (const auto& f : files)
        {
            progressValue = (float) idx++ / (float) files.size();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
            if (reader == nullptr || reader->sampleRate <= 0) { failed.add (f.getFileName()); continue; }
            const auto len = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 300.0));
            juce::AudioBuffer<float> b ((int) std::max (1u, reader->numChannels), std::max (len, 1));
            reader->read (&b, 0, len, 0, true, true);
            std::vector<float> mono ((size_t) len, 0.0f);
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
            {
                const float* d = b.getReadPointer (ch);
                for (int i = 0; i < len; ++i) mono[(size_t) i] += d[i] / (float) b.getNumChannels();
            }
            auto a = am::analyse (mono.data(), mono.size(), (float) reader->sampleRate);
            if (a.valid) added.push_back ({ f.getFileName(), a });
            else failed.add (f.getFileName());
        }
        progressValue = 1.0f;
        juce::MessageManager::callAsync ([this, aliveFlag, added, failed]
        {
            if (! *aliveFlag) return;
            for (auto& r : added) refs.push_back (r);
            rebuildCombinedReference();
            busy = false;
            status = juce::String ((int) added.size()) + u8 (" referens(er) inlästa.");
            if (! failed.isEmpty()) status << u8 (" Kunde inte använda: ") << failed.joinIntoString (", ") << u8 (" (fel format eller för kort/tyst).");
            if (capturedDI.empty()) status << u8 (" Spela nu in din gitarr (steg 2).");
        });
    });
}

void AmpMatchProcessor::clearReferences()
{
    if (busy.load()) return;
    refs.clear();
    rebuildCombinedReference();
    status = u8 ("Referenserna rensade.");
}

void AmpMatchProcessor::rebuildCombinedReference()
{
    std::vector<am::Analysis> v;
    for (auto& r : refs) v.push_back (r.analysis);
    combinedRef = am::combine (v);
    hasRef = combinedRef.valid;
    if (hasRef) refDb = combinedRef.db;
}

juce::StringArray AmpMatchProcessor::referenceNames() const
{
    juce::StringArray s;
    for (auto& r : refs) s.add (r.name);
    return s;
}

void AmpMatchProcessor::startCapture()
{
    if (busy.load()) return;
    capturePos = 0;
    capturing = true;
    status = u8 ("Spelar in... spela som du brukar, gärna 15-30 sekunder, ungefär samma stil som referensen.");
}

void AmpMatchProcessor::stopCapture()
{
    capturing = false;
    wasCapturing = false;
    finalizeCapture();
}

void AmpMatchProcessor::finalizeCapture()
{
    const int n = std::min (capturePos.load(), (int) captureBuf.size());
    capturedDI.assign (captureBuf.begin(), captureBuf.begin() + n);
    float pk = 0; for (float v : capturedDI) pk = std::max (pk, std::abs (v));
    if (n < (int) (3 * captureSr))      status = u8 ("För kort inspelning – spela minst 3 sekunder.");
    else if (pk < 0.001f)               status = u8 ("Ingen signal hördes. Kolla att gitarren kommer in i pluginet.");
    else                                status = juce::String (capturedSeconds(), 1) + u8 (" s inspelat. Tryck på \"Matcha!\".");
}

void AmpMatchProcessor::runMatch()
{
    if (! canMatch()) return;
    busy = true; progressValue = 0.0f;
    status = u8 ("Matchar... provar förstärkare och gain.");

    am::AmpParams cur;
    cur.model = (int) pModel->load(); cur.gain = pGain->load();
    cur.bass = pBass->load(); cur.mid = pMid->load(); cur.treble = pTreble->load(); cur.presence = pPresence->load();
    cur.masterDb = pMaster->load(); cur.gateDb = pGate->load(); cur.cab = pCab->load() > 0.5f;
    const bool matchGain = pMatchGain->load() > 0.5f;
    auto di = capturedDI;
    auto ref = combinedRef;
    const float rate = (float) captureSr;
    auto aliveFlag = alive;

    pool.addJob ([this, di, ref, cur, matchGain, rate, aliveFlag]
    {
        const auto r = am::match (di, rate, ref, cur, matchGain, [this] (float p) { progressValue = p; });
        juce::MessageManager::callAsync ([this, r, matchGain, aliveFlag]
        {
            if (! *aliveFlag) return;
            busy = false;
            if (! r.ok) { status = u8 ("Matchningen misslyckades – för lite ljud i inspelningen?"); return; }
            curve = r.corrDb; ownDb = r.ownDb; hasOwn = true; hasCurve = true;
            if (matchGain)
            {
                if (auto* pm = apvts.getParameter ("model")) { pm->beginChangeGesture(); pm->setValueNotifyingHost (pm->convertTo0to1 ((float) r.model)); pm->endChangeGesture(); }
                if (auto* pg = apvts.getParameter ("gain"))  { pg->beginChangeGesture(); pg->setValueNotifyingHost (pg->convertTo0to1 (r.gain)); pg->endChangeGesture(); }
            }
            if (auto* po = apvts.getParameter ("matchOn")) po->setValueNotifyingHost (1.0f);
            requestFirUpdate();
            status = u8 ("Klart! ") + (matchGain ? juce::String (am::modelName (r.model)) + ", gain " + juce::String (r.gain * 10.0f, 1) + ". " : juce::String())
                   + u8 ("Match-EQ:n är på. Finjustera med rattarna eller Match-mängd.");
        });
    });
}

void AmpMatchProcessor::resetMatch()
{
    hasCurve = false; hasOwn = false; curve = {};
    requestFirUpdate();
    status = u8 ("Match-EQ nollställd.");
}

// ---------------- state ----------------

void AmpMatchProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto st = apvts.copyState();
    juce::ValueTree m ("MATCH");
    m.setProperty ("hasCurve", hasCurve, nullptr);
    m.setProperty ("curve", bandsToString (curve), nullptr);
    m.setProperty ("hasOwn", hasOwn, nullptr);
    m.setProperty ("ownDb", bandsToString (ownDb), nullptr);
    m.setProperty ("hasRef", combinedRef.valid, nullptr);
    m.setProperty ("refDb", bandsToString (combinedRef.db), nullptr);
    m.setProperty ("refFlat", combinedRef.flatDb, nullptr);
    m.setProperty ("refDecay", combinedRef.decayDbs, nullptr);
    st.appendChild (m, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, destData);
}

void AmpMatchProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    auto m = tree.getChildWithName ("MATCH");
    if (m.isValid())
    {
        hasCurve = (bool) m.getProperty ("hasCurve", false) && stringToBands (m.getProperty ("curve").toString(), curve);
        hasOwn   = (bool) m.getProperty ("hasOwn", false)   && stringToBands (m.getProperty ("ownDb").toString(), ownDb);
        am::Analysis a;
        if ((bool) m.getProperty ("hasRef", false) && stringToBands (m.getProperty ("refDb").toString(), a.db))
        {
            a.flatDb = (float) m.getProperty ("refFlat", -15.0f);
            a.decayDbs = (float) m.getProperty ("refDecay", -20.0f);
            a.valid = true;
            refs.clear();
            refs.push_back ({ u8 ("(sparad referens)"), a });
            rebuildCombinedReference();
        }
        tree.removeChild (m, nullptr);
        requestFirUpdate();
    }
    apvts.replaceState (tree);
}

juce::AudioProcessorEditor* AmpMatchProcessor::createEditor() { return new AmpMatchEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AmpMatchProcessor(); }
