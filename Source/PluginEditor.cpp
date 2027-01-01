#include "PluginEditor.h"
#include "../HotReload/HotReloadCore.h"

#define J(text) juce::String (juce::CharPointer_UTF8 (text))

namespace Colours
{
    const juce::Colour back (0xff1b1d23), panel (0xff24272f), line (0xff343843), text (0xffe8eaf0), dim (0xff8a90a0),
                       note (0xff4f8cff), empty (0xff4a5163), bad (0xffe0525e), accent (0xffffb545);
}

static juce::Font font (float size, bool bold = false)
{
   #if JUCE_WINDOWS
    return juce::Font (juce::FontOptions ("Yu Gothic UI", size, bold ? juce::Font::bold : juce::Font::plain));
   #else
    return juce::Font (juce::FontOptions ("IPAGothic", size, bold ? juce::Font::bold : juce::Font::plain));
   #endif
}

Look::Look()
{
    setColour (juce::ResizableWindow::backgroundColourId, Colours::back);
    setColour (juce::ComboBox::backgroundColourId, Colours::panel);
    setColour (juce::ComboBox::outlineColourId, Colours::line);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::TextButton::buttonColourId, Colours::panel);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextEditor::backgroundColourId, Colours::panel);
    setColour (juce::TextEditor::outlineColourId, Colours::line);
    setColour (juce::TextEditor::focusedOutlineColourId, Colours::accent);
    setColour (juce::TextEditor::textColourId, Colours::text);
    setColour (juce::TextEditor::highlightColourId, Colours::note.withAlpha (0.5f));
    setColour (juce::CaretComponent::caretColourId, Colours::accent);
    setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::note);
    setColour (juce::Slider::rotarySliderFillColourId, Colours::note);
    setColour (juce::Slider::rotarySliderOutlineColourId, Colours::line);
    setColour (juce::Slider::thumbColourId, Colours::text);
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, Colours::dim);
    setColour (juce::ScrollBar::thumbColourId, Colours::empty);
    setDefaultSansSerifTypefaceName (font (15).getTypefaceName());
}
juce::Font Look::getComboBoxFont (juce::ComboBox&) { return font (16); }
juce::Font Look::getPopupMenuFont() { return font (16); }
juce::Font Look::getTextButtonFont (juce::TextButton&, int) { return font (14); }

// ============================================================================
Roll::Roll (UtauTrackEditor& e) : owner (e)
{
    addAndMakeVisible (bar);
    bar.addListener (this);
    bar.setAutoHide (false);
    addChildComponent (field);
    field.setFont (font (16));
    field.setSelectAllWhenFocused (true);
    field.onReturnKey = [this] { close (true, 1); };
    field.onEscapeKey = [this] { close (false, 0); };
    field.onFocusLost = [this] { close (true, 0); };
    field.setEscapeAndReturnKeysConsumed (true);
    setWantsKeyboardFocus (true);
}

void Roll::resized() { bar.setBounds (getLocalBounds().removeFromBottom (12)); updateBar(); }

juce::Rectangle<float> Roll::boxOf (int i) const
{
    const auto& n = owner.p.notes()[(size_t) i];
    const float h = juce::jmin (26.0f, (float) (getHeight() - 12 - 20) / (float) (high - low + 1));
    const float top = 20 + ((float) (getHeight() - 12 - 20) - h * (float) (high - low + 1)) / 2;
    return { (float) ((n.start - left) * perSecond), top + (float) (high - n.pitch) * h, (float) juce::jmax (3.0, (n.end - n.start) * perSecond - 1), h };
}

void Roll::songChanged()
{
    const auto& notes = owner.p.notes();
    if (! notes.empty())
    {
        low = 127; high = 0;
        for (auto& n : notes) { low = juce::jmin (low, n.pitch); high = juce::jmax (high, n.pitch); }
        const int missing = 11 - (high - low);
        if (missing > 0) { low -= missing / 2; high += missing - missing / 2; }
        low -= 1; high += 1;
        if (first) { first = false; left = juce::jmax (-0.3, notes.front().start - 0.3); }
    }
    if (opened >= (int) notes.size()) close (false, 0);
    updateBar();
    repaint();
}

void Roll::updateBar()
{
    const double end = owner.p.notes().empty() ? 10.0 : owner.p.notes().back().end + 3;
    bar.setRangeLimits (-0.5, juce::jmax (end, left + getWidth() / perSecond), juce::dontSendNotification);
    bar.setCurrentRange (left, getWidth() / perSecond, juce::dontSendNotification);
}

void Roll::scrollBarMoved (juce::ScrollBar*, double start) { close (true, 0); left = start; repaint(); }

void Roll::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel.darker (0.35f));
    const auto& notes = owner.p.notes();
    const float bottom = (float) getHeight() - 12;
    const int step = perSecond > 60 ? 1 : 5;
    g.setFont (font (11));
    for (int s = juce::jmax (0, (int) std::floor (left)); (s - left) * perSecond < getWidth(); ++s)
    {
        if (s % step != 0) continue;
        const float x = (float) ((s - left) * perSecond);
        g.setColour (Colours::line.withAlpha (0.6f));
        g.drawVerticalLine ((int) x, 18, bottom);
        g.setColour (Colours::dim);
        g.drawText (juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2), (int) x + 3, 2, 50, 14, juce::Justification::left);
    }
    if (notes.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (font (16));
        g.drawFittedText (owner.p.reaper.available() ? J ("このトラックにMIDIアイテムを置いて、メロディーを打ち込んでください")
                                                     : J ("REAPERのトラックに挿して使ってください"), getLocalBounds().reduced (20), juce::Justification::centred, 3);
        return;
    }
    for (int i = 0; i < (int) notes.size(); ++i)
    {
        const auto b = boxOf (i);
        if (b.getRight() < 0 || b.getX() > getWidth()) continue;
        const auto& n = notes[(size_t) i];
        const auto c = n.hidden ? Colours::line : owner.isBad (i) ? Colours::bad : n.lyric.isEmpty() ? Colours::empty : Colours::note;
        g.setColour (c);
        g.fillRoundedRectangle (b, 3);
        if (i == selected) { g.setColour (Colours::accent); g.drawRoundedRectangle (b.reduced (0.5f), 3, 1.5f); }
        if (n.hidden) continue;
        g.setColour (Colours::text.withAlpha (n.lyric.isEmpty() ? 0.45f : 1.0f));
        g.setFont (font (juce::jlimit (11.0f, 17.0f, b.getHeight() - 3)));
        g.drawText (n.lyric.isEmpty() ? J ("ら") : n.lyric, b.withTrimmedLeft (4).withRight (juce::jmax (b.getRight(), b.getX() + 20)), juce::Justification::centredLeft, false);
    }
    const float x = (float) ((head - left) * perSecond);
    g.setColour (Colours::accent);
    g.fillRect (x, 18.0f, 1.5f, bottom - 18);
}

int Roll::noteAt (juce::Point<float> at) const
{
    for (int i = (int) owner.p.notes().size(); --i >= 0;)
        if (! owner.p.notes()[(size_t) i].hidden && boxOf (i).expanded (0, 2).contains (at)) return i;
    return -1;
}

void Roll::mouseDown (const juce::MouseEvent& e)
{
    const int n = noteAt (e.position);
    close (true, 0);
    grabKeyboardFocus();
    if (n >= 0) open (n);
    else { selected = -1; repaint(); }
}

void Roll::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (noteAt (e.position) < 0) owner.p.reaper.goTo (juce::jmax (0.0, left + e.position.x / perSecond));
}

void Roll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    close (true, 0);
    if (e.mods.isCtrlDown())
    {
        const double at = left + e.position.x / perSecond;
        perSecond = juce::jlimit (20.0, 600.0, perSecond * std::pow (1.6, (double) w.deltaY * 2));
        left = at - e.position.x / perSecond;
    }
    else left -= (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 250 / perSecond;
    left = juce::jlimit (-0.5, juce::jmax (0.0, owner.p.notes().empty() ? 0.0 : owner.p.notes().back().end), left);
    updateBar();
    repaint();
}

bool Roll::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0)) { owner.p.undo(); return true; }
    if (k == juce::KeyPress ('y', juce::ModifierKeys::ctrlModifier, 0)) { owner.p.redo(); return true; }
    return false;
}

void Roll::follow (double seconds, bool isPlaying)
{
    if (seconds == head) return;
    head = seconds;
    if (isPlaying && ! isOpen() && (head < left || head > left + getWidth() * 0.9 / perSecond)) { left = juce::jmax (-0.5, head - getWidth() * 0.1 / perSecond); updateBar(); }
    repaint();
}

void Roll::show (int n)
{
    selected = n;
    const auto& s = owner.p.notes()[(size_t) n];
    if (s.start < left || s.end > left + getWidth() / perSecond) { left = juce::jmax (-0.5, s.start - 0.3); updateBar(); }
    repaint();
}

void Roll::open (int n)
{
    show (n);
    opened = n;
    const auto b = boxOf (n).toNearestInt();
    field.setText (owner.p.notes()[(size_t) n].lyric, false);
    field.setBounds (b.getX(), b.getCentreY() - 14, juce::jmax (90, b.getWidth()), 28);
    field.setVisible (true);
    field.grabKeyboardFocus();
    field.selectAll();
}

void Roll::close (bool keep, int step)
{
    if (opened < 0) return;
    const int n = std::exchange (opened, -1);               // (hiding the field calls this again)
    const auto text = field.getText();
    field.setVisible (false);
    const auto& notes = owner.p.notes();
    if (n >= (int) notes.size()) return;
    std::vector<int> at;                                    // more than one sound runs on over the next notes
    juce::StringArray lyrics = Lyrics::split (text);
    if (lyrics.isEmpty()) lyrics.add ({});
    for (int i = n; i < (int) notes.size() && (int) at.size() < lyrics.size(); ++i) if (! notes[(size_t) i].hidden) at.push_back (i);
    if (keep && (at.size() != 1 || lyrics[0] != notes[(size_t) n].lyric)) { owner.p.beginEdit(); owner.p.setLyrics (at, lyrics); }
    if (step == 0) return;
    int next = step > 0 ? at.back() + 1 : n - 1;
    while (next >= 0 && next < (int) notes.size() && notes[(size_t) next].hidden) next += step;
    if (next >= 0 && next < (int) notes.size()) open (next); else grabKeyboardFocus();
}

// ============================================================================
Line::Line (UtauTrackEditor& e, int n) : owner (e), number (n)
{
    field.line = this;
    addAndMakeVisible (field);
    field.setFont (font (18));
    field.setIndents (8, 5);
    field.onTextChange = [this] { typed(); };
    field.onReturnKey = [this] { owner.goToLine (number + 1); };
    field.onFocusLost = [this] { stepTaken = false; update(); };
}

bool Line::Field::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('v', juce::ModifierKeys::ctrlModifier, 0))
    {
        auto texts = juce::StringArray::fromLines (juce::SystemClipboard::getTextFromClipboard());
        texts.trim();
        texts.removeEmptyStrings();
        if (texts.size() > 1) { line->owner.writeLines (line->number, texts); return true; }
    }
    if (k.isKeyCode (juce::KeyPress::upKey)) { line->owner.goToLine (line->number - 1); return true; }
    if (k.isKeyCode (juce::KeyPress::downKey)) { line->owner.goToLine (line->number + 1); return true; }
    return juce::TextEditor::keyPressed (k);
}

void Line::typed()
{
    if (! stepTaken) { owner.p.beginEdit(); stepTaken = true; }
    shown = field.getText();
    const auto lyrics = Lyrics::split (shown);
    over = juce::jmax (0, lyrics.size() - (int) notes.size());
    owner.p.setLyrics (notes, lyrics);
    if (! notes.empty()) owner.roll.show (notes[(size_t) juce::jlimit (0, (int) notes.size() - 1, lyrics.size() - 1)]);
    repaint();
}

void Line::update()
{
    repaint();
    if (field.getText() != shown) return;                   // just typed; typed() is on its way
    juce::StringArray lyrics;
    for (const int n : notes) lyrics.add (owner.p.notes()[(size_t) n].lyric);
    const auto text = Lyrics::join (lyrics);
    if (field.hasKeyboardFocus (true))                      // not under the fingers, unless it was changed elsewhere (undo)
    {
        auto mine = Lyrics::split (field.getText());
        while (mine.size() > (int) notes.size()) mine.remove (mine.size() - 1);
        if (Lyrics::join (mine) == text) return;
    }
    over = 0;
    field.setText (text, false);
    shown = field.getText();
}

void Line::paint (juce::Graphics& g)
{
    if (notes.empty()) return;
    const double s = owner.p.notes()[(size_t) notes.front()].start;
    g.setColour (lit ? Colours::accent : Colours::dim);
    g.setFont (font (13));
    g.drawText (juce::String ((int) s / 60) + ":" + juce::String ((int) juce::jmax (0.0, s) % 60).paddedLeft ('0', 2), 6, 0, 44, getHeight(), juce::Justification::centred);
    int filled = 0;
    bool bad = false;
    for (const int n : notes) { filled += owner.p.notes()[(size_t) n].lyric.isNotEmpty(); bad = bad || owner.isBad (n); }
    auto right = getLocalBounds().removeFromRight (150);
    g.setColour (over > 0 || bad ? Colours::bad : filled == (int) notes.size() ? Colours::note : Colours::dim);
    g.drawText (over > 0 ? juce::String (over) + J ("文字あまり") : juce::String (filled) + " / " + juce::String (notes.size()) + (bad ? J ("  ない音あり") : juce::String()), right, juce::Justification::centredLeft);
}

void Line::resized() { field.setBounds (getLocalBounds().withTrimmedLeft (54).withTrimmedRight (158).reduced (0, 2)); }

// ============================================================================
UtauTrackEditor::UtauTrackEditor (UtauTrack& track) : juce::AudioProcessorEditor (track), p (track)
{
    setLookAndFeel (&look);
    for (auto* c : std::initializer_list<juce::Component*> { &voice, &color, &method, &undo, &redo, &rescan, &roll, &page }) addAndMakeVisible (c);
    addChildComponent (newer);
    voice.setTextWhenNothingSelected (J ("音源を選ぶ"));
    voice.setTextWhenNoChoicesAvailable (J ("音源がありません"));
    voice.setTooltip (J ("歌う人（OpenUtauに入っている音源）"));
    color.setTooltip (J ("声色"));
    method.setTooltip (J ("音のつなぎ方（phonemizer）。ふつうは自動のままで大丈夫です"));
    voice.onChange = color.onChange = method.onChange = [this] { chosen(); };
    undo.setButtonText (J ("元に戻す"));
    redo.setButtonText (J ("やり直す"));
    rescan.setButtonText (J ("音源を読み直す"));
    newer.setButtonText (J ("新しい版に切り替える"));
    undo.onClick = [this] { p.undo(); };
    redo.onClick = [this] { p.redo(); };
    rescan.onClick = [this] { p.singer.rescan(); };
    newer.onClick = [core = &newerCore] { const auto file = *core; juce::MessageManager::callAsync ([file] { HotReloadCore::switchTo (file); }); };
    const char* ids[] = { "volume", "vibrato", "gender", "breath", "glide" };
    const char* names[] = { "音量", "ビブラート", "声の太さ", "息", "つなぎ" };
    const char* hints[] = { "dB", "長い音にかかるビブラートの深さ", "右にするほど太い声、左にするほど細い声", "息の成分", "次の高さに移る時間（ミリ秒）" };
    for (int i = 0; i < 5; ++i)
    {
        auto& k = knobs[i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 16);
        k.slider.setTooltip (J (hints[i]));
        k.label.setText (J (names[i]), juce::dontSendNotification);
        k.label.setFont (font (12));
        k.label.setJustificationType (juce::Justification::centred);
        k.link = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.params, ids[i], k.slider);
        k.slider.setDoubleClickReturnValue (true, p.params.getParameter (ids[i])->convertFrom0to1 (p.params.getParameter (ids[i])->getDefaultValue()));
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    }
    page.setViewedComponent (&list, false);
    page.setScrollBarsShown (true, false);
    if (HotReloadCore::shellAbi() != 0)
    {
        auto number = [] (const juce::String& v) { const auto t = juce::StringArray::fromTokens (v, ".", {}); return t[0].getIntValue() * 1000000 + t[1].getIntValue() * 1000 + t[2].getIntValue(); };
        int best = number (UT_VERSION_STRING);
        for (const auto& f : HotReloadCore::downloadFolder ("UTAU Track").findChildFiles (juce::File::findFiles, false, "core-*"))
            if (const int v = number (f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("core-", false, false)); v > best) { best = v; newerCore = f; }
        newer.setVisible (newerCore != juce::File());
    }
    p.addChangeListener (this);
    p.readNow();
    setResizable (true, true);
    setResizeLimits (760, 460, 2400, 1600);
    setSize (960, 620);
    refresh();
    startTimerHz (30);
}

UtauTrackEditor::~UtauTrackEditor()
{
    stopTimer();
    p.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void UtauTrackEditor::changeListenerCallback (juce::ChangeBroadcaster*) { refresh(); }

bool UtauTrackEditor::isBad (int note) const
{
    const int i = note < (int) sungIndex.size() ? sungIndex[(size_t) note] : -1;
    return i >= 0 && i < (int) state.bad.size() && state.bad[(size_t) i] != 0 && ! p.singer.busy();
}

void UtauTrackEditor::timerCallback()
{
    const double at = p.playhead.load();
    roll.follow (at, p.playing.load());
    for (auto* l : lines)
    {
        const bool lit = p.playing.load() && ! l->notes.empty() && at >= p.notes()[(size_t) l->notes.front()].start && at <= p.notes()[(size_t) l->notes.back()].end;
        if (lit != l->lit) { l->lit = lit; l->repaint(); }
    }
    if (const auto s = status(); s != statusText) { statusText = s; repaint (0, 0, getWidth(), 112); roll.repaint(); for (auto* l : lines) l->repaint(); }
}

juce::String UtauTrackEditor::status() const
{
    switch (state.engine)
    {
        case Singer::State::noEngine: return J ("歌声エンジンが見つかりません。インストールし直してください");
        case Singer::State::failed:   return state.error;
        case Singer::State::starting: return J ("歌声エンジンを起動しています");
        default: break;
    }
    if (state.voices.empty()) return J ("音源がありません: ") + state.folder;
    if (state.missing) return J ("この曲の音源がこのパソコンにありません。選び直してください");
    if (state.error.isNotEmpty()) return J ("歌えませんでした: ") + state.error;
    if (p.notes().empty()) return {};
    if (p.singer.busy()) return J ("歌っています ") + juce::String (state.sung) + " / " + juce::String (state.phrases);
    return J ("準備OK");
}

void UtauTrackEditor::refresh()
{
    state = p.singer.state();
    sungIndex = p.sungIndex();
    fillVoices();
    const auto phrases = phrasesOf (p.notes());
    while (lines.size() > (int) phrases.size()) lines.removeLast();
    while (lines.size() < (int) phrases.size()) list.addAndMakeVisible (lines.add (new Line (*this, lines.size())));
    for (int i = 0; i < lines.size(); ++i) { lines[i]->notes = phrases[(size_t) i]; lines[i]->update(); }
    list.setSize (juce::jmax (100, page.getWidth() - 12), lines.size() * 36);
    for (int i = 0; i < lines.size(); ++i) lines[i]->setBounds (0, i * 36, list.getWidth(), 36);
    undo.setEnabled (p.canUndo());
    redo.setEnabled (p.canRedo());
    roll.songChanged();
    repaint();
}

void UtauTrackEditor::fillVoices()
{
    const auto c = p.choice();
    juce::String key = c.voice + "|";
    for (auto& v : state.voices) key << v.id << "|";
    if (key != voicesShown)
    {
        voicesShown = key;
        voices = state.voices;
        methods = state.phonemizers;
        std::stable_sort (methods.begin(), methods.end(), [] (const PhonemizerInfo& a, const PhonemizerInfo& b) { return (a.language == "JA") > (b.language == "JA"); });
        voice.clear (juce::dontSendNotification);
        for (int i = 0; i < (int) voices.size(); ++i) voice.addItem (voices[(size_t) i].name.isEmpty() ? voices[(size_t) i].id : voices[(size_t) i].name, i + 1);
        method.clear (juce::dontSendNotification);
        method.addItem (J ("つなぎ方: 自動"), 1);
        for (int i = 0; i < (int) methods.size(); ++i) method.addItem ("[" + methods[(size_t) i].tag + "] " + methods[(size_t) i].name, i + 2);
        color.clear (juce::dontSendNotification);
        pictureOf = {};
        for (auto& v : voices)
        {
            if (v.id != c.voice) continue;
            for (int i = 0; i < v.colors.size(); ++i) color.addItem (v.colors[i].isEmpty() ? J ("声色: 標準") : v.colors[i], i + 1);
            pictureOf = v.picture;
        }
        picture = pictureOf.isEmpty() ? juce::Image() : juce::ImageFileFormat::loadFrom (juce::File (pictureOf));
        color.setVisible (color.getNumItems() > 1);
        resized();
    }
    int v = 0, m = 1, k = 0;
    for (int i = 0; i < (int) voices.size(); ++i)
        if (voices[(size_t) i].id == c.voice) { v = i + 1; k = juce::jmax (0, voices[(size_t) i].colors.indexOf (c.color)) + 1; }
    for (int i = 0; i < (int) methods.size(); ++i) if (methods[(size_t) i].id == c.phonemizer) m = i + 2;
    voice.setSelectedId (v, juce::dontSendNotification);
    method.setSelectedId (m, juce::dontSendNotification);
    color.setSelectedId (k, juce::dontSendNotification);
}

void UtauTrackEditor::chosen()
{
    auto c = p.choice();
    const auto before = c.voice;
    if (voice.getSelectedId() > 0) c.voice = voices[(size_t) voice.getSelectedId() - 1].id;
    c.phonemizer = method.getSelectedId() > 1 ? methods[(size_t) method.getSelectedId() - 2].id : juce::String();
    c.color = {};
    if (c.voice == before)
    {
        for (auto& v : voices) if (v.id == c.voice && color.getSelectedId() > 0) c.color = v.colors[color.getSelectedId() - 1];
    }
    else c.phonemizer = {};                                 // another voice, another way
    p.choose (c);
}

void UtauTrackEditor::writeLines (int from, const juce::StringArray& texts)
{
    p.beginEdit();
    for (int i = 0; i < texts.size() && from + i < lines.size(); ++i) p.setLyrics (lines[from + i]->notes, Lyrics::split (texts[i]));
    refresh();
}

void UtauTrackEditor::goToLine (int n)
{
    if (n < 0 || n >= lines.size()) return;
    lines[n]->field.grabKeyboardFocus();
    const auto view = page.getViewArea();
    const auto b = lines[n]->getBounds();
    if (b.getY() < view.getY()) page.setViewPosition (0, b.getY());
    else if (b.getBottom() > view.getBottom()) page.setViewPosition (0, b.getBottom() - view.getHeight());
    if (! lines[n]->notes.empty()) roll.show (lines[n]->notes.front());
}

void UtauTrackEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::back);
    const juce::Rectangle<float> box (12, 12, 84, 84);
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (box, 6);
    if (picture.isValid())
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path round;
        round.addRoundedRectangle (box, 6);
        g.reduceClipRegion (round);
        g.drawImage (picture, box, juce::RectanglePlacement::fillDestination);
    }
    g.setColour (state.engine == Singer::State::ready && state.error.isEmpty() && ! state.missing ? Colours::dim : Colours::accent);
    g.setFont (font (14));
    g.drawText (statusText, 108, 78, getWidth() - 108 - 380, 20, juce::Justification::centredLeft);
    g.setColour (Colours::dim);
    g.setFont (font (13));
    g.drawText (J ("歌詞　1音に1文字ずつ入ります。音符をクリックしても書けます。「ー」は音をのばす、「・」は空ける"), 14, page.getY() - 24, getWidth() - 220, 20, juce::Justification::centredLeft);
}

void UtauTrackEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto top = r.removeFromTop (88);
    top.removeFromLeft (96);
    auto right = top.removeFromRight (360);
    for (auto& k : knobs)
    {
        auto one = right.removeFromLeft (72);
        k.label.setBounds (one.removeFromTop (16));
        k.slider.setBounds (one);
    }
    auto first = top.removeFromTop (28);
    if (color.isVisible()) { color.setBounds (first.removeFromRight (juce::jmin (130, first.getWidth() / 3))); first.removeFromRight (6); }
    voice.setBounds (first.withTrimmedRight (8).withWidth (juce::jmin (360, first.getWidth() - 8)));
    top.removeFromTop (6);
    auto second = top.removeFromTop (26);
    rescan.setBounds (second.removeFromRight (112).reduced (4, 0));
    method.setBounds (second.withWidth (juce::jmin (300, second.getWidth())));
    r.removeFromTop (8);
    roll.setBounds (r.removeFromTop (juce::jmax (150, r.getHeight() * 45 / 100)));
    r.removeFromTop (4);
    auto buttons = r.removeFromTop (26);
    redo.setBounds (buttons.removeFromRight (84).reduced (2, 1));
    undo.setBounds (buttons.removeFromRight (84).reduced (2, 1));
    newer.setBounds (buttons.removeFromRight (160).reduced (2, 1));
    page.setBounds (r);
    list.setSize (juce::jmax (100, page.getWidth() - 12), lines.size() * 36);
    for (int i = 0; i < lines.size(); ++i) lines[i]->setBounds (0, i * 36, list.getWidth(), 36);
}
