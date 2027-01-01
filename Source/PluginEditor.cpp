#include "PluginEditor.h"

static juce::Colour kindColour (Kind k)
{
    static constexpr juce::uint32 c[] = { 0xffe0705f, 0xffe6a552, 0xffe8cf5c, 0xff6fc276, 0xff57c0a8, 0xff58b4d6, 0xff6c93e8, 0xff9f85e6, 0xffd879b8, 0xffb58ad8, 0xffe58a94, 0xff93a4b8, 0xff8d939e };
    return juce::Colour (c[(int) k]);
}

namespace C
{
    const juce::Colour bg { 0xff17191d }, panel { 0xff23272e }, panelHi { 0xff2f353f }, accent { 0xff5fb3a1 }, warm { 0xffd9a25f },
                       text { 0xffe4e6ea }, dim { 0xff8d939e }, error { 0xffe07a6a }, loop { 0xffa98ee6 };
}

static juce::Font font (float size, bool bold = false) { return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain); }

static juce::String niceName (const juce::String& path)
{
    return path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false).upToLastOccurrenceOf (".", false, false).replaceCharacter ('_', ' ');
}

static const char* const pageNames[] = { "Drums", "Fill", "Cymbals", "Risers" };

static void drawStar (juce::Graphics& g, juce::Rectangle<float> r, bool on)
{
    juce::Path p;
    p.addStar (r.getCentre(), 5, r.getWidth() * 0.22f, r.getWidth() * 0.5f, 0.0f);
    if (on) { g.setColour (C::warm); g.fillPath (p); }
    else    { g.setColour (C::dim.withAlpha (0.55f)); g.strokePath (p, juce::PathStrokeType (1.2f)); }
}

static void drawDice (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto d = r.withSizeKeepingCentre (12.0f, 12.0f);
    g.drawRoundedRectangle (d, 2.5f, 1.2f);
    for (auto o : { -3.0f, 0.0f, 3.0f }) g.fillEllipse (d.getCentreX() + o - 1.1f, d.getCentreY() + o - 1.1f, 2.2f, 2.2f);
}

static void drawShuffle (juce::Graphics& g, juce::Rectangle<float> r)   // two arrows that change places
{
    const auto d = r.withSizeKeepingCentre (13.0f, 8.0f);
    juce::Path p;
    for (bool down : { false, true })
    {
        const float a = down ? d.getY() : d.getBottom(), b = down ? d.getBottom() : d.getY(), x = d.getX(), end = d.getRight();
        p.startNewSubPath (x, a); p.lineTo (x + 3.0f, a); p.lineTo (x + 8.5f, b); p.lineTo (end, b);
        p.startNewSubPath (end - 2.5f, b - 2.5f); p.lineTo (end, b); p.lineTo (end - 2.5f, b + 2.5f);
    }
    g.strokePath (p, juce::PathStrokeType (1.3f));
}

static void drawReset (juce::Graphics& g, juce::Rectangle<float> r)     // a round arrow, back to the start
{
    const auto c = r.getCentre();
    const float rad = 4.8f, from = -0.9f;
    juce::Path p;
    p.addCentredArc (c.x, c.y, rad, rad, 0.0f, from, from + 5.0f, true);
    g.strokePath (p, juce::PathStrokeType (1.4f));
    const auto tip = c.getPointOnCircumference (rad, from);
    juce::Path head;
    head.addTriangle (tip.x - 3.4f, tip.y + 1.9f, tip.x - 1.9f, tip.y - 3.6f, tip.x + 2.6f, tip.y + 1.6f);
    g.fillPath (head);
}

// ---- look -------------------------------------------------------------------
SpliceDrumPadEditor::Look::Look()
{
    setColour (juce::ResizableWindow::backgroundColourId, C::bg);
    setColour (juce::TextButton::buttonColourId, C::panelHi);
    setColour (juce::TextButton::buttonOnColourId, C::accent.darker (0.35f));
    setColour (juce::TextButton::textColourOffId, C::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::Label::textColourId, C::dim);
    setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::backgroundColourId, C::bg);
    setColour (juce::TextEditor::outlineColourId, C::panelHi);
    setColour (juce::TextEditor::focusedOutlineColourId, C::accent);
    setColour (juce::TextEditor::textColourId, C::text);
    setColour (juce::ScrollBar::thumbColourId, C::dim.withAlpha (0.5f));
    setColour (juce::PopupMenu::backgroundColourId, C::panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, C::accent.darker (0.4f));
    setColour (juce::ToggleButton::textColourId, C::text);
    setColour (juce::ToggleButton::tickColourId, C::warm);
    setColour (juce::Slider::textBoxTextColourId, C::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, C::panelHi);
}

void SpliceDrumPadEditor::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto r = juce::Rectangle<int> (x, y, w, h).toFloat().withSizeKeepingCentre ((float) juce::jmin (w, h) - 6.0f, (float) juce::jmin (w, h) - 6.0f);
    const auto c = r.getCentre();
    const float rad = r.getWidth() * 0.5f - 2.0f, a = a0 + pos * (a1 - a0);
    const float zero = a0 + (float) s.valueToProportionOfLength (s.getDoubleClickReturnValue()) * (a1 - a0);
    juce::Path back, front;
    back.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true);
    front.addCentredArc (c.x, c.y, rad, rad, 0, juce::jmin (a, zero), juce::jmax (a, zero), true);
    g.setColour (C::panelHi.brighter (0.1f));
    g.strokePath (back, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (s.isEnabled() ? C::accent : C::dim.withAlpha (0.4f));
    g.strokePath (front, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (s.isEnabled() ? C::text : C::dim);
    g.drawLine ({ c.getPointOnCircumference (rad * 0.3f, a), c.getPointOnCircumference (rad * 0.75f, a) }, 2.5f);
}

void SpliceDrumPadEditor::Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& col, bool over, bool down)
{
    g.setColour (down ? col.brighter (0.25f) : over ? col.brighter (0.12f) : col);
    g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (0.5f), 4.0f);
}

juce::Font SpliceDrumPadEditor::Look::getTextButtonFont (juce::TextButton& b, int h) { return font (juce::jmin (b.getWidth() < 72 && b.getButtonText().length() > 9 ? 11.0f : 13.5f, h * 0.6f)); }

// ---- browser ----------------------------------------------------------------
SpliceDrumPadEditor::Browser::Browser (SpliceDrumPadEditor& e) : ed (e)
{
    for (auto* b : { &folder, &rescan }) addAndMakeVisible (*b);
    rescan.setTooltip ("Look for newly downloaded samples");
    rescan.onClick = [this] { ed.proc.library.rescan(); };
    addAndMakeVisible (search);
    search.setTextToShowWhenEmpty ("Search  (Up / Down to step through)", C::dim);
    search.setFont (font (14.0f));
    search.setIndents (8, 5);
    search.onTextChange = [this] { refresh(); };
    search.onEscapeKey = [this] { search.setText ({}, false); refresh(); };
    for (int k = -1; k < numKinds; ++k)
    {
        auto* b = kinds.add (new juce::TextButton (k < 0 ? "All" : kindName ((Kind) k)));
        addAndMakeVisible (b);
        if (k >= 0) b->setColour (juce::TextButton::buttonOnColourId, kindColour ((Kind) k).darker (0.55f));
        b->onClick = [this, k] { showKind (k); };
    }
    addChildComponent (risers);
    risers.setToggleState (true, juce::dontSendNotification);
    risers.onClick = [this] { refresh(); };
    risers.setTooltip ("On: under FX and All, only sounds whose name or folder says riser, uplifter, swell, reverse...  Off: everything");
    for (auto* t : { &favourites, &dry }) { addAndMakeVisible (*t); t->onClick = [this] { refresh(); }; }
    favourites.setTooltip ("Also narrows what the dice pick from");
    dry.setTooltip ("Only short sounds without a long tail. Also narrows what the dice pick from.");
    addAndMakeVisible (count);
    count.setJustificationType (juce::Justification::centredRight);
    count.setFont (font (12.0f));
    addAndMakeVisible (list);
    list.setRowHeight (32);
}

void SpliceDrumPadEditor::Browser::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (24);
    rescan.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    folder.setBounds (top);
    r.removeFromTop (6);
    search.setBounds (r.removeFromTop (28));
    r.removeFromTop (6);
    const int perRow = 4, gap = 4, w = (r.getWidth() - gap * (perRow - 1)) / perRow;
    for (int i = 0; i < kinds.size(); i += perRow)
    {
        auto line = r.removeFromTop (22);
        for (int k = i; k < juce::jmin (i + perRow, kinds.size()); ++k) { kinds[k]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (gap); }
        r.removeFromTop (gap);
    }
    auto line = r.removeFromTop (24);
    favourites.setBounds (line.removeFromLeft (118));
    risers.setBounds (line.withWidth (98));
    dry.setBounds (line.removeFromLeft (86));
    count.setBounds (line);
    r.removeFromTop (4);
    list.setBounds (r);
}

void SpliceDrumPadEditor::Browser::paint (juce::Graphics& g)
{
    g.setColour (C::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
}

const SampleInfo* SpliceDrumPadEditor::Browser::at (int row) const
{
    const auto& items = ed.proc.library.items();
    if (! juce::isPositiveAndBelow (row, (int) rows.size()) || rows[(size_t) row] >= (int) items.size()) return nullptr;
    return &items[(size_t) rows[(size_t) row]];
}

void SpliceDrumPadEditor::Browser::showKind (int k) { kind = k; refresh(); if (list.getSelectedRow() < 0) list.scrollToEnsureRowIsOnscreen (0); }

void SpliceDrumPadEditor::Browser::refresh()
{
    const auto& lib = ed.proc.library;
    const auto f = lib.getFolder();
    folder.setButtonText (f == juce::File() ? "Choose the Splice folder..." : f.getParentDirectory().getFileName() + "/" + f.getFileName());
    folder.setTooltip (f.getFullPathName());
    for (int i = 0; i < kinds.size(); ++i) kinds[i]->setToggleState (i - 1 == kind, juce::dontSendNotification);
    const auto terms = juce::StringArray::fromTokens (search.getText().toLowerCase(), " ", "");
    rows.clear();
    for (int i = 0; i < (int) lib.items().size(); ++i)
    {
        const auto& s = lib.items()[(size_t) i];
        if (risers.isVisible() && risers.getToggleState() && (kind < 0 || kind == (int) Kind::fx))
        {
            if (! isRiser (s)) continue;                        // (some are reversed cymbals)
        }
        else if (kind >= 0 && (int) s.kind != kind) continue;
        if (favourites.getToggleState() && ! s.favourite) continue;
        if (dry.isVisible() && dry.getToggleState() && ! s.isDry()) continue;
        bool ok = true;
        for (auto& t : terms) ok = ok && s.lower.contains (t);
        if (ok) rows.push_back (i);
    }
    count.setText (lib.isScanning() ? "Reading... " + juce::String ((int) lib.items().size()) : juce::String ((int) rows.size()) + " sounds", juce::dontSendNotification);
    list.updateContent();
    list.repaint();
    // keep the selected lane's sound marked
    const auto path = ed.laneCopy().path;
    int row = -1;
    for (int i = 0; i < (int) rows.size() && row < 0; ++i) if (at (i)->file.getFullPathName() == path) row = i;
    if (row >= 0) list.selectRow (row, true, true); else list.deselectAllRows();
}

void SpliceDrumPadEditor::Browser::step (int delta)
{
    if (rows.empty()) return;
    const int row = juce::jlimit (0, (int) rows.size() - 1, list.getSelectedRow() < 0 ? 0 : list.getSelectedRow() + delta);
    if (auto* s = at (row)) { const auto copy = *s; ed.useSample (copy, ed.selected); }
    list.scrollToEnsureRowIsOnscreen (row);
}

void SpliceDrumPadEditor::Browser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool isSelected)
{
    auto* s = at (row);
    if (s == nullptr) return;
    if (isSelected)   g.fillAll (C::accent.withAlpha (0.28f));
    else if (row % 2) g.fillAll (juce::Colours::white.withAlpha (0.025f));
    g.setColour (kindColour (s->kind));
    g.fillRoundedRectangle (2.0f, 6.0f, 3.0f, (float) h - 12.0f, 1.5f);
    auto r = juce::Rectangle<int> (0, 0, w, h).withTrimmedLeft (11).withTrimmedRight (6);
    drawStar (g, r.removeFromRight (18).withSizeKeepingCentre (15, 15).toFloat(), s->favourite);
    r.removeFromRight (4);
    auto info = r.removeFromRight (42);
    g.setFont (font (11.0f));
    g.setColour (s->isDry() ? C::accent : C::dim);
    g.drawText (juce::String (s->seconds, s->seconds < 10.0 ? 2 : 0) + " s", info.removeFromTop (h / 2), juce::Justification::bottomRight);
    if (s->isDry() || s->loop) { g.setColour (s->loop ? C::loop : C::accent); g.drawText (s->loop ? "loop" : "dry", info, juce::Justification::topRight); }
    r.removeFromRight (6);
    g.setColour (C::text);
    g.setFont (font (13.0f));
    g.drawText (niceName (s->file.getFileName()), r.removeFromTop (h / 2 + 1), juce::Justification::bottomLeft, true);
    g.setColour (C::dim);
    g.setFont (font (11.0f));
    g.drawText (s->pack, r, juce::Justification::topLeft, true);
}

void SpliceDrumPadEditor::Browser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    auto* s = at (row);
    if (s == nullptr) return;
    const auto copy = *s;
    if (e.x > list.getVisibleRowWidth() - 28) ed.proc.library.toggleFavourite (copy.file.getFullPathName());
    else ed.useSample (copy, ed.selected);
}

juce::var SpliceDrumPadEditor::Browser::getDragSourceDescription (const juce::SparseSet<int>& r)
{
    auto* s = at (r[0]);
    return s != nullptr ? juce::var ("sample:" + s->file.getFullPathName()) : juce::var();
}

juce::String SpliceDrumPadEditor::Browser::getTooltipForRow (int row) { auto* s = at (row); return s != nullptr ? s->file.getFullPathName() : juce::String(); }

// ---- presets ----------------------------------------------------------------
SpliceDrumPadEditor::PresetList::PresetList (SpliceDrumPadEditor& e, Presets& p) : ed (e), store (p)
{
    for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &saveButton, (juce::Component*) &search, (juce::Component*) &count, (juce::Component*) &list }) addAndMakeVisible (c);
    for (auto* t : { &name, (juce::TextEditor*) &search, &renamer }) { t->setFont (font (14.0f)); t->setIndents (8, 5); }
    name.setTextToShowWhenEmpty (store.fills ? "Name for this fill" : store.patterns ? "Name for this pattern" : "Name for these sounds", C::dim);
    name.setTooltip (store.fills ? "Saves the fill you see: its samples, cuts and length" : store.patterns ? "Saves the steps of the pattern you see, with its swing, not the sounds" : "Saves all sounds with their settings, not the patterns");
    name.onReturnKey = saveButton.onClick = [this] { save(); };
    name.onEscapeKey = [this] { name.setText ({}, false); };
    saveButton.setColour (juce::TextButton::buttonColourId, C::accent.darker (0.45f));
    saveButton.setTooltip (name.getTooltip());
    search.setTextToShowWhenEmpty ("Search  (Up / Down to step through)", C::dim);
    search.onTextChange = [this] { show(); };
    search.onEscapeKey = [this] { search.setText ({}, false); show(); };
    search.onKey = [this] (const juce::KeyPress& k) { return ed.keyPressed (k); };
    count.setJustificationType (juce::Justification::centredRight);
    count.setFont (font (12.0f));
    list.setRowHeight (38);
    list.addChildComponent (renamer);
    renamer.onReturnKey = renamer.onFocusLost = [this] { endRename (true); };
    renamer.onEscapeKey = [this] { endRename (false); };
}

void SpliceDrumPadEditor::PresetList::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (28);
    saveButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    name.setBounds (top);
    r.removeFromTop (6);
    search.setBounds (r.removeFromTop (28));
    count.setBounds (r.removeFromTop (20));
    list.setBounds (r);
}

void SpliceDrumPadEditor::PresetList::paint (juce::Graphics& g)
{
    g.setColour (C::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    if (! all.empty()) return;
    g.setColour (C::dim);
    g.setFont (font (13.0f));
    g.drawFittedText (store.fills ? "No fill presets yet.\nType a name and press Save: it keeps the samples, cuts and length of the fill you see."
                       : store.patterns ? "No pattern presets yet.\nType a name and press Save: it keeps the steps of the pattern you see, not the sounds."
                                      : "No sound presets yet.\nType a name and press Save: it keeps the sounds and their settings, not the patterns.", list.getBounds().reduced (16).removeFromTop (90), juce::Justification::centredTop, 4);
}

void SpliceDrumPadEditor::PresetList::refresh() { all = store.list(); show(); }

void SpliceDrumPadEditor::PresetList::show()
{
    endRename (false);
    const auto terms = juce::StringArray::fromTokens (search.getText().toLowerCase(), " ", "");
    rows.clear();
    for (auto& p : all)
        if (std::all_of (terms.begin(), terms.end(), [&] (const juce::String& t) { return p.name.toLowerCase().contains (t); })) rows.push_back (p);
    count.setText (juce::String ((int) rows.size()) + (rows.size() == 1 ? " preset" : " presets"), juce::dontSendNotification);
    list.updateContent();
    select (current);
    repaint();
}

void SpliceDrumPadEditor::PresetList::select (const juce::File& f)
{
    current = f;
    const auto it = std::find_if (rows.begin(), rows.end(), [&] (const Preset& p) { return p.file == f; });
    if (it != rows.end()) list.selectRow ((int) (it - rows.begin())); else list.deselectAllRows();
    list.repaint();
}

void SpliceDrumPadEditor::PresetList::save()
{
    if (store.nothingToSave (ed.proc.project())) { ed.message (store.fills ? "This fill is empty" : store.patterns ? "This pattern is empty" : "There are no sounds to save yet", true); return; }
    const auto f = store.add (name.getText(), ed.proc.project());
    if (f == juce::File()) { ed.message ("Could not write to " + store.folder.getFullPathName(), true); return; }
    name.setText ({}, false);
    search.setText ({}, false);
    current = f;
    refresh();
    ed.message ("Saved \"" + f.getFileNameWithoutExtension() + "\"");
}

void SpliceDrumPadEditor::PresetList::load (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
    const auto p = rows[(size_t) row];
    const int left = ed.proc.loadPreset (store, p.file);
    if (left < 0) { ed.message ("\"" + p.name + "\" cannot be read", true); select (current); return; }
    select (p.file);
    const juce::String stays = store.fills ? "\"." : store.patterns ? "\". The sounds stay." : "\". The pattern stays.";
    if (const int n = ed.proc.numMissing (store.fills); n > 0 && ! store.patterns) ed.message ("Loaded \"" + p.name + "\", but " + juce::String (n) + (n == 1 ? " sound is" : " sounds are") + " no longer on this computer", true);
    else if (left > 0) ed.message ("Loaded \"" + p.name + "\", but there was no room for " + juce::String (left) + (left == 1 ? " lane" : " lanes"), true);
    else ed.message ("Loaded \"" + p.name + stays);
    if (store.fills)
    {
        ed.fill.current = -1; ed.fill.clearPicked();
        ed.selectLane (firstLayer, false);
        if (! ed.isPlaying() && ed.proc.project().sounds[1]) ed.proc.setFreeRun (true, 1);  // to hear it
    }
}

void SpliceDrumPadEditor::PresetList::step (int delta)
{
    if (rows.empty()) return;
    load (juce::jlimit (0, (int) rows.size() - 1, list.getSelectedRow() < 0 ? 0 : list.getSelectedRow() + delta));
}

void SpliceDrumPadEditor::PresetList::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool isSelected)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
    if (isSelected)   g.fillAll (C::accent.withAlpha (0.28f));
    else if (row % 2) g.fillAll (juce::Colours::white.withAlpha (0.025f));
    auto r = juce::Rectangle<int> (0, 0, w, h).withTrimmedLeft (10);
    const auto dots = r.removeFromRight (30).toFloat();
    g.setColour (C::dim);
    for (int i = -1; i <= 1; ++i) g.fillEllipse (dots.getCentreX() + i * 5.0f - 1.3f, dots.getCentreY() - 1.3f, 2.6f, 2.6f);
    const auto& p = rows[(size_t) row];
    if (! p.kinds.empty())                                      // a small picture of the steps
    {
        const auto pic = r.removeFromRight (100).toFloat().reduced (0.0f, 5.0f);
        r.removeFromRight (8);
        const float cw = pic.getWidth() / (float) p.pattern.numSteps(), ch = juce::jmin (6.0f, pic.getHeight() / (float) p.kinds.size());
        const float y0 = pic.getCentreY() - ch * (float) p.kinds.size() * 0.5f;
        for (size_t l = 0; l < p.kinds.size(); ++l)
            for (int s = 0; s < p.pattern.numSteps(); ++s)
            {
                const int vel = p.pattern.steps[l][(size_t) s].vel;
                g.setColour (vel > 0 ? kindColour (p.kinds[l]).withMultipliedAlpha (0.45f + 0.55f * (float) vel / 127.0f) : juce::Colours::white.withAlpha (0.05f));
                g.fillRect (pic.getX() + (float) s * cw, y0 + (float) l * ch, juce::jmax (1.0f, cw - 0.6f), juce::jmax (1.0f, ch - 1.0f));
            }
    }
    g.setColour (C::text);
    g.setFont (font (14.0f));
    g.drawText (rows[(size_t) row].name, r.removeFromTop (h / 2 + 2), juce::Justification::bottomLeft, true);
    g.setColour (C::dim);
    g.setFont (font (11.0f));
    g.drawText (rows[(size_t) row].info, r, juce::Justification::topLeft, true);
}

void SpliceDrumPadEditor::PresetList::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.x > list.getVisibleRowWidth() - 30) { select (current); menu (row); }
    else load (row);
}

void SpliceDrumPadEditor::PresetList::menu (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
    const auto p = rows[(size_t) row];
    juce::PopupMenu m, sure;
    sure.addItem (3, "Yes, delete it");
    m.addSectionHeader (p.name);
    m.addItem (1, "Rename");
    m.addItem (2, store.fills ? "Replace with the fill you see" : store.patterns ? "Replace with the pattern you see" : "Replace with the sounds loaded now");
    m.addSubMenu ("Delete", sure);
    m.addItem (4, "Show the file");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, p] (int r)
    {
        if (r == 1) { for (int i = 0; i < (int) rows.size(); ++i) if (rows[(size_t) i].file == p.file) startRename (i); }
        else if (r == 2)
        {
            if (store.nothingToSave (ed.proc.project())) { ed.message ("There is nothing to save", true); return; }
            if (! store.write (p.file, ed.proc.project())) { ed.message ("Could not write the file", true); return; }
            current = p.file;
            refresh();
            ed.message ("Replaced \"" + p.name + "\"");
        }
        else if (r == 3)
        {
            if (! p.file.moveToTrash()) { ed.message ("Could not delete the file", true); return; }
            refresh();
            ed.message ("\"" + p.name + "\" is in the recycle bin");
        }
        else if (r == 4) p.file.revealToUser();
    });
}

void SpliceDrumPadEditor::PresetList::startRename (int row)
{
    list.scrollToEnsureRowIsOnscreen (row);
    renaming = rows[(size_t) row].file;
    renamer.setBounds (list.getRowPosition (row, true).reduced (4));
    renamer.setText (rows[(size_t) row].name, false);
    renamer.setVisible (true);
    renamer.toFront (false);
    renamer.grabKeyboardFocus();
    renamer.selectAll();
}

void SpliceDrumPadEditor::PresetList::endRename (bool keep)
{
    if (renaming == juce::File()) return;
    const auto from = std::exchange (renaming, juce::File());   // hiding the field takes its focus, which calls this again
    const auto text = renamer.getText();
    renamer.setVisible (false);
    if (! keep) return;
    const auto to = store.rename (from, text);
    if (to == juce::File()) { ed.message ("Could not rename it", true); return; }
    if (current == from) current = to;
    refresh();
}

// ---- grid -------------------------------------------------------------------
juce::Rectangle<int> SpliceDrumPadEditor::Grid::row (int lane) const
{
    const int n = juce::jmax (8, (int) ed.proc.project().lanes.size());
    const int h = juce::jlimit (24, 48, (getHeight() - rulerHeight) / n);
    return { 0, rulerHeight + lane * h, getWidth(), h };
}

juce::Rectangle<int> SpliceDrumPadEditor::Grid::icon (int lane, Zone z) const
{
    const auto r = row (lane).withWidth (headWidth);
    const int right = headWidth - 10, w = 21;
    const int i = z == solo ? 0 : z == mute ? 1 : z == lock ? 2 : z == dice ? 3 : 4;
    return juce::Rectangle<int> (right - (i + 1) * (w + 3), 0, w, 20).withCentre ({ right - i * (w + 3) - w / 2, r.getCentreY() });
}

juce::Rectangle<float> SpliceDrumPadEditor::Grid::cell (int lane, int step) const
{
    const int n = ed.proc.project().pattern().numSteps();
    const float w = (float) (getWidth() - headWidth - 6) / (float) n;
    return { (float) headWidth + step * w, (float) row (lane).getY() + 2.0f, w, (float) row (lane).getHeight() - 4.0f };
}

SpliceDrumPadEditor::Grid::Spot SpliceDrumPadEditor::Grid::find (juce::Point<int> p) const
{
    const auto& proj = ed.proc.project();
    for (int i = 0; i < (int) proj.lanes.size(); ++i)
        if (row (i).contains (p))
        {
            for (auto z : { star, dice, lock, mute, solo }) if (icon (i, z).expanded (1, 3).contains (p)) return { i, z, -1 };
            if (p.x < headWidth) return { i, name, -1 };
            const int n = proj.pattern().numSteps();
            const int s = (int) ((p.x - headWidth) * n / juce::jmax (1.0f, (float) (getWidth() - headWidth - 6)));
            return { i, steps, juce::jlimit (0, n - 1, s) };
        }
    return {};
}

void SpliceDrumPadEditor::Grid::paint (juce::Graphics& g)
{
    g.setColour (C::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    const auto& proj = ed.proc.project();
    const auto snap = ed.proc.getSnapshot();
    const int n = proj.pattern().numSteps(), playing = ed.proc.playingStep();
    g.setFont (font (11.0f));
    for (int s = 0; s < n; s += 4)
    {
        g.setColour (s % 16 == 0 ? C::text : C::dim);
        g.drawText (s % 16 == 0 ? juce::String (s / 16 + 1) : juce::String (s / 16 + 1) + "." + juce::String (s % 16 / 4 + 1),
                    cell (0, s).withY (2.0f).withHeight (16.0f).withWidth (40.0f).translated (3.0f, 0.0f), juce::Justification::centredLeft);
    }
    for (int i = 0; i < (int) proj.lanes.size(); ++i)
    {
        const auto& l = proj.lanes[(size_t) i];
        const auto col = kindColour (l.kind);
        const auto r = row (i);
        const bool heard = snap == nullptr || i >= (int) snap->project.lanes.size() || snap->audible (i);
        if (i == ed.selected || i == dropLane)
        {
            g.setColour (i == dropLane ? C::warm.withAlpha (0.25f) : C::accent.withAlpha (0.16f));
            g.fillRect (r.reduced (3, 0));
        }
        auto head = r.withWidth (icon (i, star).getX() - 4).withTrimmedLeft (8);
        g.setColour (col.withAlpha (0.45f + 0.55f * light[(size_t) i]));
        g.fillRoundedRectangle (head.removeFromLeft (5).toFloat().reduced (0.0f, 4.0f), 2.0f);
        head.removeFromLeft (7);
        g.setColour (heard ? C::text : C::dim);
        g.setFont (font (13.0f, true));
        g.drawText (juce::String (kindName (l.kind)) + (l.loop && l.kind != Kind::drumLoop && l.kind != Kind::topLoop ? " loop" : ""), head.removeFromTop (r.getHeight() / 2 + 1), juce::Justification::bottomLeft);
        const bool missing = ed.proc.isMissing (i);
        g.setColour (missing ? C::error : C::dim);
        g.setFont (font (11.0f));
        g.drawText (missing ? "File not found" : l.path.isEmpty() ? "click, then pick a sound" : niceName (l.path), head, juce::Justification::topLeft, true);

        if (l.path.isNotEmpty()) drawStar (g, icon (i, star).toFloat().withSizeKeepingCentre (16.0f, 16.0f), ed.proc.library.isFavourite (l.path));
        for (auto z : { dice, lock, mute, solo })
        {
            const auto b = icon (i, z).toFloat();
            const bool on = z == lock ? l.lock : z == mute ? l.mute : z == solo ? l.solo : false;
            g.setColour (on ? (z == lock ? C::warm : z == mute ? C::error : C::accent) : C::panelHi);
            g.fillRoundedRectangle (b, 4.0f);
            g.setColour (on ? C::bg : l.lock && z == dice ? C::dim.withAlpha (0.35f) : C::text.withAlpha (0.8f));
            if (z == dice) drawDice (g, b);
            else if (z == lock)
            {
                const auto c = b.getCentre();
                g.fillRoundedRectangle (c.x - 5.0f, c.y - 1.0f, 10.0f, 7.0f, 1.5f);
                juce::Path p;
                p.addCentredArc (c.x, c.y - 1.5f, 3.2f, 4.0f, on ? 0.0f : 0.5f, -1.57f, 1.57f, true);
                g.strokePath (p, juce::PathStrokeType (1.5f));
            }
            else { g.setFont (font (12.0f, true)); g.drawText (z == mute ? "M" : "S", b, juce::Justification::centred); }
        }
        for (int s = 0; s < n; ++s)
        {
            const auto& st = proj.pattern().steps[(size_t) i][(size_t) s];
            auto c = cell (i, s).reduced (juce::jmin (1.5f, cell (i, s).getWidth() * 0.08f), 1.0f);
            g.setColour ((s / 4) % 2 == 0 ? C::panelHi : C::panelHi.darker (0.18f));
            g.fillRoundedRectangle (c, 3.0f);
            if (st.vel > 0)
            {
                const float v = st.vel / 127.0f;
                const auto on = heard ? col : col.withSaturation (0.15f).darker (0.4f);
                g.setColour (on.withAlpha (0.22f));
                g.fillRoundedRectangle (c, 3.0f);
                g.setColour (on.withMultipliedBrightness (0.75f + 0.25f * v));
                g.fillRoundedRectangle (c.withTrimmedTop (c.getHeight() * (1.0f - v)), 3.0f);
                if (st.roll > 1)
                {
                    g.setColour (C::bg);
                    for (int k = 1; k < st.roll; ++k) g.fillRect (c.getX() + c.getWidth() * k / st.roll - 0.75f, c.getY(), 1.5f, c.getHeight());
                }
            }
            if (s == playing) { g.setColour (juce::Colours::white.withAlpha (0.28f)); g.fillRoundedRectangle (c, 3.0f); }
        }
    }
    g.setColour (C::dim.withAlpha (0.5f));
    const float bottom = (float) row ((int) proj.lanes.size() - 1).getBottom();
    for (int s = 16; s < n; s += 16) g.drawVerticalLine ((int) cell (0, s).getX(), (float) rulerHeight - 14.0f, bottom);
}

void SpliceDrumPadEditor::Grid::mouseDown (const juce::MouseEvent& e)
{
    const auto spot = find (e.getPosition());
    painting = holding = false; velStep = -1;
    if (spot.lane < 0) return;
    if (spot.zone == steps)
    {
        ed.selectLane (spot.lane);
        const auto old = ed.proc.project().pattern().steps[(size_t) spot.lane][(size_t) spot.step];
        if (e.mods.isPopupMenu()) { stepMenu (spot.lane, spot.step); return; }
        ed.proc.endGroup();
        paintLane = spot.lane; lastPainted = spot.step;
        if (e.mods.isAltDown() || e.mods.isShiftDown())         // drag up / down = strength of this hit
        {
            if (old.vel > 0) { velStep = spot.step; velStart = old.vel; }
            return;
        }
        erasing = old.vel > 0;
        if (erasing) { holding = true; velStart = old.vel; return; }    // a click: off. Up or down: strength. To the side: off, and those it passes
        painting = true;
        ed.proc.edit ([&] (Project& p) { p.pattern().steps[(size_t) spot.lane][(size_t) spot.step] = Step { 100, 1 }; }, "paint");
        if (ed.proc.playingStep() < 0) ed.proc.previewLane (spot.lane);
        return;
    }
    if (e.mods.isPopupMenu()) { ed.selectLane (spot.lane); laneMenu (spot.lane); return; }
    const auto l = (size_t) spot.lane;
    if (spot.zone == mute) ed.proc.edit ([l] (Project& p) { p.lanes[l].mute = ! p.lanes[l].mute; });
    else if (spot.zone == solo) ed.proc.edit ([l] (Project& p) { p.lanes[l].solo = ! p.lanes[l].solo; });
    else if (spot.zone == lock) ed.proc.edit ([l] (Project& p) { p.lanes[l].lock = ! p.lanes[l].lock; });
    else if (spot.zone == star)
    {
        const auto path = ed.proc.project().lanes[l].path;
        if (path.isEmpty()) return;
        ed.proc.library.toggleFavourite (path);
        ed.message ((ed.proc.library.isFavourite (path) ? "Added to the favorites: " : "No longer a favorite: ") + niceName (path));
    }
    else if (spot.zone == dice)
    {
        ed.selectLane (spot.lane);
        if (ed.proc.project().lanes[l].lock) { ed.message ("This lane is locked"); return; }
        if (ed.proc.randomise (spot.lane, ed.browser.favourites.getToggleState(), ed.browser.dry.getToggleState()) == 0)
            ed.message ("No other sound of this kind to pick from", true);
        else if (ed.proc.playingStep() < 0) ed.proc.previewLane (spot.lane);
    }
    else { ed.showPage (Page::sounds); ed.selectLane (spot.lane); ed.proc.previewLane (spot.lane); }
}

void SpliceDrumPadEditor::Grid::mouseDrag (const juce::MouseEvent& e)
{
    if (holding)
    {
        const int x = std::abs (e.getDistanceFromDragStartX()), y = std::abs (e.getDistanceFromDragStartY());
        if (juce::jmax (x, y) < 5) return;
        holding = false;
        if (y > x) velStep = lastPainted; else { painting = true; eraseHeld(); }
    }
    if (velStep >= 0)
    {
        const int v = juce::jlimit (1, 127, velStart - e.getDistanceFromDragStartY());
        ed.proc.edit ([&] (Project& p) { p.pattern().steps[(size_t) paintLane][(size_t) velStep].vel = (juce::uint8) v; }, "velocity");
        ed.message ("Strength " + juce::String (v));
        return;
    }
    if (! painting) return;
    const auto spot = find ({ e.x, row (paintLane).getCentreY() });
    if (spot.zone != steps || spot.step == lastPainted) return;
    const int a = juce::jmin (spot.step, lastPainted), b = juce::jmax (spot.step, lastPainted);
    lastPainted = spot.step;
    ed.proc.edit ([&] (Project& p)
    {
        for (int s = a; s <= b; ++s)
        {
            auto& st = p.pattern().steps[(size_t) paintLane][(size_t) s];
            if (erasing) st = {}; else if (st.vel == 0) st = { 100, 1 };
        }
    }, "paint");
}

void SpliceDrumPadEditor::Grid::eraseHeld()
{
    ed.proc.edit ([&] (Project& p) { p.pattern().steps[(size_t) paintLane][(size_t) lastPainted] = {}; }, "paint");
}

void SpliceDrumPadEditor::Grid::mouseUp (const juce::MouseEvent&)
{
    if (holding) eraseHeld();
    painting = holding = false;
    velStep = -1;
    ed.proc.endGroup();
}

void SpliceDrumPadEditor::Grid::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto spot = find (e.getPosition());
    if (spot.zone != steps || w.deltaY == 0.0f) return;
    const auto st = ed.proc.project().pattern().steps[(size_t) spot.lane][(size_t) spot.step];
    if (st.vel == 0) return;
    const int v = juce::jlimit (1, 127, st.vel + (w.deltaY > 0.0f ? 6 : -6));
    ed.proc.edit ([&] (Project& p) { p.pattern().steps[(size_t) spot.lane][(size_t) spot.step].vel = (juce::uint8) v; },
                  "wheel" + juce::String (spot.lane * 100 + spot.step));
    ed.message ("Strength " + juce::String (v));
}

juce::String SpliceDrumPadEditor::Grid::getTooltip()
{
    switch (find (getMouseXYRelative()).zone)
    {
        case name:  return "Click: hear it and pick a sound for it.  Right-click: more";
        case star:  return "Favorite: the same star as in the list of sounds";
        case dice:  return "Another sound of the same kind";
        case lock:  return "Locked: random never changes this sound";
        case mute:  return "Mute";
        case solo:  return "Solo";
        case steps: return "Click, drag to the side: on, off.  Drag up or down on a hit (or mouse wheel): strength.  Right-click: rolls";
        case none:  break;
    }
    return {};
}

void SpliceDrumPadEditor::Grid::itemDropped (const SourceDetails& d)
{
    const int lane = find (d.localPosition).lane;
    dropLane = -1;
    repaint();
    if (auto* s = ed.proc.library.find (d.description.toString().fromFirstOccurrenceOf ("sample:", false, false)); s != nullptr && lane >= 0)
    {
        const auto copy = *s;
        ed.selectLane (lane, false);
        ed.useSample (copy, lane);
    }
}

void SpliceDrumPadEditor::Grid::stepMenu (int lane, int step)
{
    juce::PopupMenu m;
    const auto st = ed.proc.project().pattern().steps[(size_t) lane][(size_t) step];
    m.addSectionHeader ("Hits in this step");
    for (int r : { 1, 2, 3, 4, 6, 8 }) m.addItem (r, r == 1 ? "1  (normal)" : juce::String (r) + "  (roll)", true, st.vel > 0 && st.roll == r);
    m.addSectionHeader ("Strength");
    for (int v : { 127, 100, 70, 40 }) m.addItem (1000 + v, v == 127 ? "Accent" : v == 100 ? "Normal" : v == 70 ? "Soft" : "Ghost", true, st.vel == v);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, lane, step] (int r)
    {
        if (r == 0) return;
        ed.proc.edit ([&] (Project& p)
        {
            auto& s = p.pattern().steps[(size_t) lane][(size_t) step];
            if (r > 1000) s.vel = (juce::uint8) (r - 1000);
            else { s.roll = (juce::uint8) r; if (s.vel == 0) s.vel = 100; }
        });
    });
}

void SpliceDrumPadEditor::Grid::laneMenu (int lane)
{
    juce::PopupMenu m, kinds, fill;
    const auto& proj = ed.proc.project();
    for (int k = 0; k < numKinds; ++k) kinds.addItem (100 + k, kindName ((Kind) k), true, (int) proj.lanes[(size_t) lane].kind == k);
    for (int e : { 1, 2, 4, 8 }) fill.addItem (200 + e, e == 1 ? "Every step" : "Every " + juce::String (e) + " steps");
    m.addSubMenu ("Kind (what the dice pick)", kinds);
    m.addSubMenu ("Fill steps", fill);
    m.addItem (1, "Clear steps");
    m.addItem (2, "Remove sound", proj.lanes[(size_t) lane].path.isNotEmpty());
    m.addSeparator();
    m.addItem (4, "Show file in folder", proj.lanes[(size_t) lane].path.isNotEmpty());
    m.addItem (3, "Remove lane", proj.lanes.size() > 1);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, lane] (int r)
    {
        const auto l = (size_t) lane;
        if (r == 0 || l >= ed.proc.project().lanes.size()) return;
        if (r == 4) { juce::File (ed.proc.project().lanes[l].path).revealToUser(); return; }
        ed.proc.edit ([&] (Project& p)
        {
            if (r == 1) p.pattern().steps[l].fill ({});
            else if (r == 2) p.lanes[l].path.clear();
            else if (r == 3)
            {
                p.lanes.erase (p.lanes.begin() + lane);
                for (auto& pat : p.patterns)
                {
                    for (size_t i = l; i + 1 < (size_t) maxLanes; ++i) pat.steps[i] = pat.steps[i + 1];
                    pat.steps[(size_t) maxLanes - 1].fill ({});
                }
            }
            else if (r >= 200) { for (int s = 0; s < maxSteps; ++s) p.pattern().steps[l][(size_t) s] = s % (r - 200) == 0 ? Step { 100, 1 } : Step {}; }
            else if (r >= 100) p.lanes[l].kind = (Kind) (r - 100);
        });
        ed.selectLane (juce::jmin (ed.selected, (int) ed.proc.project().lanes.size() - 1));
    });
}

// ---- fill -------------------------------------------------------------------
static void paintAddRow (juce::Graphics&, juce::Rectangle<int>, juce::Rectangle<int> dice, bool drop);

SpliceDrumPadEditor::FillView::FillView (SpliceDrumPadEditor& e) : ed (e)
{
    for (juce::Component* c : { (juce::Component*) &stopDrums, (juce::Component*) &plain, (juce::Component*) &random, (juce::Component*) &stutter, (juce::Component*) &copyRow, (juce::Component*) &removeRow,
                                (juce::Component*) &everyLabel, (juce::Component*) &barsLabel, (juce::Component*) &lengthLabel, (juce::Component*) &gridLabel }) addAndMakeVisible (c);
    for (int i = 0; i < numFills; ++i)
    {
        auto* b = fills.add (new juce::TextButton ("Fill " + juce::String (i + 1)));
        addAndMakeVisible (b);
        b->setTooltip ("Shift + click: copy the current fill here");
        b->onClick = [this, i]
        {
            const bool copy = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
            ed.proc.edit ([&] (Project& p) { if (copy) p.fills[(size_t) i] = p.fill(); p.currentFill = i; });
            current = -1;
            clearPicked();
            ed.browser.refresh();
        };
    }
    for (int bars : { 1, 2, 4, 8, 16 })
    {
        auto* b = every.add (new juce::TextButton (juce::String (bars)));
        addAndMakeVisible (b);
        b->setTooltip ("The fill ends on every " + (bars == 1 ? juce::String() : bars == 2 ? juce::String ("2nd ") : juce::String (bars) + "th ") + "bar line, counted from the start of the song. With \"Only on MIDI\" in REAPER it comes once, at the end of the note");
        b->onClick = [this, bars] { ed.proc.edit ([&] (Project& p) { p.fill().every = bars; p.fill().length = juce::jmin (p.fill().length, bars * 16); }); };
    }
    for (int n : { 4, 8, 16, 32 })
    {
        auto* b = lengths.add (new juce::TextButton (n == 4 ? "1 beat" : n == 8 ? "2 beats" : n == 16 ? "1 bar" : "2 bars"));
        addAndMakeVisible (b);
        b->onClick = [this, n]
        {
            ed.proc.edit ([&] (Project& p)
            {
                auto& f = p.fill();
                const int old = f.length;
                f.length = juce::jmin (n, f.every * 16);
                // an uncut one-shot stays at the start of the fill
                for (auto& l : f.layers) if (! l.sound.loop && l.cuts == plainCuts (false, 16, old, f.grid)) l.cuts = plainCuts (false, 16, f.length, f.grid);
            });
            clearPicked();
            if (current < ed.proc.project().fill().firstCell()) { current = -1; ed.detail.repaint(); }
            if (n > ed.proc.project().fill().length) ed.message ("2 bars need \"every 2\" or more");
        };
    }
    for (int n : { 1, 2 })
    {
        auto* b = grids.add (new juce::TextButton (n == 1 ? "1/16" : "1/8"));
        addAndMakeVisible (b);
        b->setTooltip (n == 1 ? "Every step is a 16th" : "Every step is an 8th: half as many, twice as long.  Back to 1/16: as it was, if you changed nothing");
        b->onClick = [this, n]
        {
            if (ed.proc.project().fill().grid == n) return;
            current = -1; clearPicked();
            ed.proc.edit ([n] (Project& p) { changeGrid (p.fill(), n); });
            ed.detail.repaint();
        };
    }
    gridLabel.setText ("Step", juce::dontSendNotification);
    stopDrums.setTooltip ("On: the drums stop where the first layer starts to play.  Off: the pattern goes on underneath");
    stopDrums.onClick = [this] { const bool b = stopDrums.getToggleState(); ed.proc.edit ([b] (Project& p) { p.fill().stopDrums = b; }); };
    everyLabel.setText ("every", juce::dontSendNotification);
    barsLabel.setText ("bars", juce::dontSendNotification);
    lengthLabel.setText ("Length", juce::dontSendNotification);
    for (auto* l : { &everyLabel, &barsLabel, &lengthLabel, &gridLabel }) l->setFont (font (12.5f));
    plain.setTooltip ("The selected layer as it was recorded");
    random.setTooltip ("Cuts the selected layer up and puts the parts in a new order. Every click is different.");
    stutter.setTooltip ("Repeats that get faster towards the bar line");
    random.setColour (juce::TextButton::buttonColourId, C::accent.darker (0.45f));
    auto chop = [this] (SpliceDrumPadProcessor::Chop how)
    {
        if (ed.laneCopy().path.isEmpty()) { ed.message ("Pick a sound for this layer first"); return; }
        ed.proc.chop (layer(), how);
        if (! ed.isPlaying() && ed.proc.project().sounds[1]) ed.proc.setFreeRun (true, 1);
    };
    plain.onClick = [chop] { chop (SpliceDrumPadProcessor::Chop::plain); };
    random.onClick = [chop] { chop (SpliceDrumPadProcessor::Chop::random); };
    copyRow.setTooltip ("The selected layer once more, with its sound, settings and cuts. Right-click a layer to copy it to another fill.");
    removeRow.setTooltip ("Takes the selected layer away");
    copyRow.onClick = [this] { copyLayer (layer()); };
    removeRow.onClick = [this] { removeLayer (layer()); };
    stutter.onClick = [chop] { chop (SpliceDrumPadProcessor::Chop::stutter); };
}

void SpliceDrumPadEditor::FillView::refresh()
{
    const auto& p = ed.proc.project();
    const auto& f = p.fill();
    for (int i = 0; i < numFills; ++i)
    {
        fills[i]->setToggleState (i == p.currentFill, juce::dontSendNotification);
        fills[i]->setColour (juce::TextButton::textColourOffId, p.fills[(size_t) i].empty() ? C::dim.withAlpha (0.7f) : C::text);
    }
    for (int i = 0; i < every.size(); ++i) { every[i]->setToggleState (f.every == 1 << i, juce::dontSendNotification); every[i]->setEnabled (! ed.endsWithNotes()); }
    for (auto* l : { &everyLabel, &barsLabel }) l->setEnabled (! ed.endsWithNotes());
    for (int i = 0; i < lengths.size(); ++i) lengths[i]->setToggleState (f.length == 4 << i, juce::dontSendNotification);
    for (int i = 0; i < grids.size(); ++i) grids[i]->setToggleState (f.grid == i + 1, juce::dontSendNotification);
    stopDrums.setToggleState (f.stopDrums, juce::dontSendNotification);
    copyRow.setEnabled (rows() < maxLayers);
    removeRow.setEnabled (rows() > 1 || ! f.empty());
    const auto snap = ed.proc.getSnapshot();
    for (int i = 0; i < maxLayers; ++i)
    {
        auto& pk = peaks[(size_t) i];
        const auto loop = snap->loops[(size_t) (firstLayer + i)];
        if (pk.of == loop) continue;
        pk = { loop, {} };
        if (loop == nullptr) continue;
        const int n = loop->steps * peaksPerStep;
        const float top = juce::jmax (0.001f, loop->audio.getMagnitude (0, loop->audio.getNumSamples()));
        for (int k = 0; k < n; ++k)
        {
            const int a = (int) ((juce::int64) loop->audio.getNumSamples() * k / n), b = (int) ((juce::int64) loop->audio.getNumSamples() * (k + 1) / n);
            pk.values.push_back (loop->audio.getMagnitude (a, juce::jmax (1, b - a)) / top);
        }
    }
    repaint();
}

void SpliceDrumPadEditor::FillView::resized()
{
    auto r = getLocalBounds().reduced (10, 6);
    auto a = r.removeFromTop (26);
    for (auto* b : fills) { b->setBounds (a.removeFromLeft (52)); a.removeFromLeft (3); }
    a.removeFromLeft (14);
    everyLabel.setBounds (a.removeFromLeft (44));
    for (auto* b : every) { b->setBounds (a.removeFromLeft (28)); a.removeFromLeft (3); }
    barsLabel.setBounds (a.removeFromLeft (44));
    a.removeFromLeft (8);
    gridLabel.setBounds (a.removeFromLeft (38));
    for (auto* b : grids) { b->setBounds (a.removeFromLeft (44)); a.removeFromLeft (3); }
    r.removeFromTop (5);
    a = r.removeFromTop (26);
    lengthLabel.setBounds (a.removeFromLeft (50));
    for (auto* b : lengths) { b->setBounds (a.removeFromLeft (62)); a.removeFromLeft (3); }
    a.removeFromLeft (14);
    stopDrums.setBounds (a.removeFromLeft (196));
    a = r.removeFromBottom (24);
    auto b2 = a.removeFromLeft (headWidth - 10).withTrimmedRight (8);
    copyRow.setBounds (b2.removeFromLeft (92)); b2.removeFromLeft (4);
    removeRow.setBounds (b2.removeFromLeft (76));
    plain.setBounds (a.removeFromLeft (76)); a.removeFromLeft (4);
    random.setBounds (a.removeFromLeft (110)); a.removeFromLeft (4);
    stutter.setBounds (a.removeFromLeft (80));
    note = a.reduced (8, 0);
}

juce::Rectangle<int> SpliceDrumPadEditor::FillView::row (int l) const
{
    const int top = headerHeight + rulerHeight, h = juce::jlimit (22, 84, (getHeight() - top - footerHeight - 4) / (rows() + (hasAddRow() ? 1 : 0)));
    return { 0, top + l * h, getWidth(), h };
}

juce::Rectangle<int> SpliceDrumPadEditor::FillView::icon (int l, Zone z) const
{
    const int i = z == solo ? 0 : z == mute ? 1 : z == reset ? 2 : z == shuffle ? 3 : z == dice || z == addDice ? 4 : 5, w = 21;
    return juce::Rectangle<int> (0, 0, w, juce::jmin (20, row (l).getHeight() - 2)).withCentre ({ headWidth - 20 - i * (w + 3), row (l).getCentreY() });
}

juce::Rectangle<float> SpliceDrumPadEditor::FillView::cell (int l, int c) const
{
    const auto& f = ed.proc.project().fill();
    const float w = (float) (getWidth() - headWidth - 14) / (float) f.length;
    return { (float) headWidth + (float) (c - f.firstCell()) * w, (float) row (l).getY() + 2.0f, w * (float) f.grid, (float) row (l).getHeight() - 4.0f };
}

SpliceDrumPadEditor::FillView::Spot SpliceDrumPadEditor::FillView::find (juce::Point<int> p) const
{
    const auto& f = ed.proc.project().fill();
    if (hasAddRow() && row (rows()).contains (p)) return { -1, icon (rows(), addDice).expanded (3, 4).contains (p) ? addDice : add, -1 };
    for (int i = 0; i < rows(); ++i)
        if (row (i).contains (p))
        {
            for (auto z : { star, dice, shuffle, reset, mute, solo }) if (icon (i, z).expanded (1, 4).contains (p)) return { i, z, -1 };
            if (p.x < headWidth) return { i, name, -1 };
            return { i, cells, juce::jlimit (f.firstCell(), fillCells - f.grid, f.firstCell() + (int) (((float) p.x - cell (i, f.firstCell()).getX()) / cell (i, 0).getWidth()) * f.grid) };
        }
    return {};
}

bool SpliceDrumPadEditor::FillView::canReset (int i) const
{
    auto f = ed.proc.project().fill();
    return resetCuts (f, i, ed.proc.phraseSteps (firstLayer + i));
}

Cut* SpliceDrumPadEditor::FillView::selectedCut (Project& p) const
{
    return isLayer (ed.selected) && current >= p.fill().firstCell() ? &p.fill().layers[(size_t) layer()].cuts[(size_t) current] : nullptr;
}

void SpliceDrumPadEditor::FillView::paint (juce::Graphics& g)
{
    g.setColour (C::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    const auto& f = ed.proc.project().fill();
    g.setColour (C::dim);
    g.setFont (font (11.0f));
    if (note.getWidth() > 130 && ! ed.proc.project().sounds[1]) g.drawFittedText ("Silent: the speaker beside \"Fill\" is off", note, juce::Justification::centredRight, 2);
    else if (note.getWidth() > 130 && ed.endsWithNotes()) g.drawFittedText ("\"Only on MIDI\" is on: the right edge is the end of the note", note, juce::Justification::centredRight, 2);
    const auto snap = ed.proc.getSnapshot();
    const int grid = f.grid, playing = ed.proc.playingCell() < 0 ? -1 : ed.proc.playingCell() / grid * grid, first = f.firstCell();
    g.setFont (font (11.0f));
    for (int c = first; c < fillCells; c += 4)
    {
        const int left = (fillCells - c) / 4;
        g.setColour (C::dim);
        g.drawText (juce::String (left) + (left == 1 ? " beat to go" : f.length > 16 ? "" : " beats to go"), cell (0, c).withY ((float) headerHeight).withHeight ((float) rulerHeight).withWidth (90.0f).translated (3.0f, 0.0f), juce::Justification::centredLeft);
    }
    for (int i = 0; i < rows(); ++i)
    {
        const int slot = firstLayer + i;
        const auto& l = f.layers[(size_t) i];
        const auto& s = l.sound;
        const auto r = row (i);
        const auto col = kindColour (s.kind);
        const bool heard = snap->audible (slot), missing = ed.proc.isMissing (slot);
        if (slot == ed.selected || i == dropLayer)
        {
            g.setColour (i == dropLayer ? C::warm.withAlpha (0.25f) : C::accent.withAlpha (0.16f));
            g.fillRect (r.reduced (3, 0));
        }
        auto head = r.withWidth (icon (i, star).getX() - 4).withTrimmedLeft (8);
        g.setColour (col.withAlpha (0.45f + 0.55f * light[(size_t) i]));
        g.fillRoundedRectangle (head.removeFromLeft (5).toFloat().reduced (0.0f, 5.0f), 2.0f);
        head.removeFromLeft (7);
        g.setColour (heard ? C::text : C::dim);
        g.setFont (font (13.0f, true));
        const bool flat = r.getHeight() < 34;                   // number and sound side by side
        if (flat) g.drawText (juce::String (i + 1), head.removeFromLeft (16), juce::Justification::centredLeft, true);
        else g.drawText ("Layer " + juce::String (i + 1) + (s.path.isEmpty() || s.kind == Kind::fill ? "" : "  " + juce::String (kindName (s.kind))), head.removeFromTop (r.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
        g.setColour (missing ? C::error : C::dim);
        g.setFont (font (11.0f));
        g.drawText (missing ? "File not found" : s.path.isEmpty() ? "click, then pick a sound" : niceName (s.path), head, flat ? juce::Justification::centredLeft : juce::Justification::topLeft, true);
        if (s.path.isNotEmpty()) drawStar (g, icon (i, star).toFloat().withSizeKeepingCentre (16.0f, 16.0f), ed.proc.library.isFavourite (s.path));
        for (auto z : { dice, shuffle, reset, mute, solo })
        {
            const auto b = icon (i, z).toFloat();
            const bool lit = z == mute ? s.mute : z == solo ? s.solo : false;
            g.setColour (lit ? (z == mute ? C::error : C::accent) : C::panelHi);
            g.fillRoundedRectangle (b, 4.0f);
            g.setColour (lit ? C::bg : C::text.withAlpha (0.8f));
            if (z == dice) drawDice (g, b);
            else if (z == shuffle) { if (s.path.isEmpty()) g.setColour (C::dim.withAlpha (0.35f)); drawShuffle (g, b); }
            else if (z == reset) { if (s.path.isEmpty() || ! canReset (i)) g.setColour (C::dim.withAlpha (0.35f)); drawReset (g, b); }
            else { g.setFont (font (12.0f, true)); g.drawText (z == mute ? "M" : "S", b, juce::Justification::centred); }
        }
        const auto& pk = peaks[(size_t) i];
        const int steps = pk.of != nullptr ? pk.of->steps : 16, shift = juce::roundToInt (s.start * steps), bars = peaksPerStep * grid;
        for (int c = first; c < fillCells; c += grid)
        {
            const auto& x = l.cuts[(size_t) c];
            const auto b = cell (i, c).reduced (juce::jmin (1.5f, cell (i, c).getWidth() * 0.06f), 1.0f);
            g.setColour ((c / 4) % 2 == 0 ? C::panelHi : C::panelHi.darker (0.18f));
            g.fillRoundedRectangle (b, 3.0f);
            if (x.vel > 0 && s.path.isNotEmpty())
            {
                const float v = x.vel / 127.0f;
                const auto lit = heard ? col : col.withSaturation (0.15f).darker (0.4f);
                g.setColour (lit.withAlpha (0.22f));
                g.fillRoundedRectangle (b, 3.0f);
                if (s.loop && ! pk.values.empty())
                {
                    const float w = b.getWidth() / (float) bars;
                    for (int k = 0; k < bars; ++k)
                    {
                        const int from = (((x.part + shift) % steps) * peaksPerStep + (x.back ? bars - 1 - k : k)) % (steps * peaksPerStep);
                        const float left = 1.0f - std::fmod (((float) k + 0.5f) / (float) bars * (float) x.roll, 1.0f);       // of this repeat
                        const float h = juce::jmax (0.03f, pk.values[(size_t) from] * (left < f.fade ? (float) fadeCurve (left / f.fade) : 1.0f)) * b.getHeight() * 0.92f;
                        g.setColour (lit.withMultipliedBrightness (0.6f + 0.4f * v));
                        g.fillRect (b.getX() + (float) k * w, b.getCentreY() - h * 0.5f, w + 0.3f, h);
                    }
                    if (b.getWidth() > 17.0f)
                    {
                        g.setColour (C::text.withAlpha (0.75f));
                        g.setFont (font (9.5f));
                        g.drawText (juce::String ((x.part + shift) % steps + 1), b.reduced (2.0f, 0.0f).removeFromTop (12.0f), juce::Justification::centredLeft);
                    }
                }
                else
                {
                    g.setColour (lit.withMultipliedBrightness (0.75f + 0.25f * v));
                    g.fillRoundedRectangle (b.withTrimmedTop (b.getHeight() * (1.0f - v)), 3.0f);
                }
                g.setColour (C::bg);
                for (int k = 1; k < x.roll; ++k) g.fillRect (b.getX() + b.getWidth() * (float) k / (float) x.roll - 1.0f, b.getY(), 2.0f, b.getHeight());
                if (x.back)
                {
                    juce::Path t;
                    const auto q = b.withTrimmedTop (b.getHeight() - 11.0f);
                    t.addTriangle (q.getCentreX() - 4.0f, q.getCentreY(), q.getCentreX() + 3.0f, q.getCentreY() - 4.0f, q.getCentreX() + 3.0f, q.getCentreY() + 4.0f);
                    g.setColour (C::text);
                    g.fillPath (t);
                }
            }
            if (c == playing) { g.setColour (juce::Colours::white.withAlpha (0.28f)); g.fillRoundedRectangle (b, 3.0f); }
            if (has (picked, i, c) && x.vel > 0) { g.setColour (C::warm.withAlpha (0.22f)); g.fillRoundedRectangle (b, 3.0f); g.setColour (C::warm); g.drawRoundedRectangle (b.expanded (0.5f), 3.0f, 1.8f); }
            else if (c == current && slot == ed.selected && ! several()) { g.setColour (C::warm); g.drawRoundedRectangle (b.expanded (0.5f), 3.0f, 1.8f); }
        }
    }
    if (hasAddRow()) paintAddRow (g, row (rows()), icon (rows(), addDice), dropLayer == rows());
    // the bar line everything leads to
    const float x = cell (0, fillCells - grid).getRight() + 3.0f;
    g.setColour (C::warm);
    g.fillRect (x, (float) headerHeight + 4.0f, 2.5f, (float) (row (rows() - 1).getBottom() - headerHeight) - 4.0f);
    if (f.length > 16) { g.setColour (C::dim.withAlpha (0.5f)); g.drawVerticalLine ((int) cell (0, 16).getX(), (float) headerHeight + 4.0f, (float) row (rows() - 1).getBottom()); }
}

// Ctrl as everywhere in Windows, Alt as it was in older versions
static bool copyKey (const juce::ModifierKeys& m) { return m.isCtrlDown() || m.isAltDown(); }

void SpliceDrumPadEditor::FillView::mouseDown (const juce::MouseEvent& e)
{
    const auto spot = find (e.getPosition());
    paintLayer = moveLayer = -1;
    erasing = false;
    if (spot.zone == add) { addLayer(); return; }
    if (spot.zone == addDice) { addRandom(); return; }
    if (spot.layer < 0) return;
    const int slot = firstLayer + spot.layer;
    const auto i = (size_t) spot.layer;
    const auto l = ed.proc.project().fill().layers[i];
    if (spot.zone == cells && l.sound.path.isNotEmpty())
    {
        const bool filled = l.cuts[(size_t) spot.cell].vel > 0, menu = e.mods.isPopupMenu() && e.mods.isShiftDown();
        pickOff = pickOne = startedCopy = onlyThis = false;
        if (e.mods.isPopupMenu() && ! menu)
        {
            erasing = true;
            erasedTo = e.getPosition();
            ed.proc.endGroup();
            if (! isLayer (ed.selected)) ed.selectLane (slot);
            setMouseCursor (juce::MouseCursor::CrosshairCursor);
            eraseCuts (erasedTo);
            return;
        }
        if (! menu && (copyKey (e.mods) || e.mods.isShiftDown()))
        {
            const bool range = e.mods.isShiftDown();
            if (! range && ! filled) { ed.message ("Ctrl + drag a cut: a copy.  Right-click or right-drag: silent"); return; }
            if (range)
            {
                if (anchorLayer < 0) { anchorLayer = current >= 0 ? layer() : spot.layer; anchorCell = current >= 0 ? current : spot.cell; }
                if (! copyKey (e.mods)) picked = {};
                const auto& f = ed.proc.project().fill();
                for (int k = juce::jmin (anchorLayer, spot.layer); k <= juce::jmax (anchorLayer, spot.layer); ++k)
                    for (int c = juce::jmin (anchorCell, spot.cell); c <= juce::jmax (anchorCell, spot.cell); ++c)
                        if (f.layers[(size_t) k].cuts[(size_t) c].vel > 0 && f.layers[(size_t) k].sound.path.isNotEmpty()) put (picked, k, c);
            }
            else
            {
                startedCopy = true;
                onlyThis = ! has (picked, spot.layer, spot.cell);
                if (! several()) picked = targets();
                pickOff = has (picked, spot.layer, spot.cell);
                put (picked, spot.layer, spot.cell);
                anchorLayer = spot.layer; anchorCell = spot.cell;
            }
            current = spot.cell;
            ed.selectLane (slot);
            if (filled) startMove (spot);
            int n = 0; for (auto m : picked) n += juce::BigInteger ((juce::int64) m).countNumberOfSetBits();
            ed.message (juce::String (n) + (n == 1 ? " cut" : " cuts") + " selected.  Drag: move (Ctrl: a copy), up or down: strength.  Delete: silent.  Shift + right-click: more");
            ed.detail.repaint();
            repaint();
            return;
        }
        if (has (picked, spot.layer, spot.cell) && filled) pickOne = ! menu;
        else picked = {};
        anchorLayer = spot.layer; anchorCell = spot.cell;
        current = spot.cell;
        ed.selectLane (slot);
        if (menu) { cutMenu (spot.layer, spot.cell); repaint(); return; }
        if (l.cuts[(size_t) spot.cell].vel == 0)
        {
            ed.proc.endGroup();
            paintLayer = spot.layer;
            lastPainted = spot.cell + 1;
            mouseDrag (e);
        }
        else startMove (spot);
        ed.detail.repaint();
        repaint();
        if (! ed.isPlaying()) ed.proc.previewLane (slot, spot.cell);
        return;
    }
    if (e.mods.isPopupMenu()) { ed.selectLane (slot); layerMenu (spot.layer); return; }
    if (spot.zone == star) { if (l.sound.path.isNotEmpty()) ed.proc.library.toggleFavourite (l.sound.path); }
    else if (spot.zone == mute) ed.proc.edit ([&] (Project& p) { auto& s = p.fill().layers[i].sound; s.mute = ! s.mute; });
    else if (spot.zone == solo) ed.proc.edit ([&] (Project& p) { auto& s = p.fill().layers[i].sound; s.solo = ! s.solo; });
    else if (spot.zone == dice)
    {
        ed.selectLane (slot);
        if (ed.proc.randomise (slot, ed.browser.favourites.getToggleState(), ed.browser.dry.getToggleState()) == 0) ed.message ("No other sound of this kind to pick from", true);
        else if (! ed.isPlaying()) ed.proc.previewLane (slot);
        ed.browser.refresh();
    }
    else if (spot.zone == reset)
    {
        ed.selectLane (slot);
        if (l.sound.path.isEmpty()) { ed.message ("Pick a sound for this layer first"); return; }
        clearPicked();
        if (! ed.proc.resetOrder (spot.layer)) ed.message ("This layer is not shuffled");
        else if (! ed.isPlaying() && ed.proc.project().sounds[1]) ed.proc.setFreeRun (true, 1);
    }
    else if (spot.zone == shuffle)
    {
        ed.selectLane (slot);
        if (l.sound.path.isEmpty()) { ed.message ("Pick a sound for this layer first"); return; }
        clearPicked();
        if (! ed.proc.shuffle (spot.layer)) ed.message ("Nothing to shuffle: every step of this layer is the same");
        else if (! ed.isPlaying() && ed.proc.project().sounds[1]) ed.proc.setFreeRun (true, 1);
    }
    else { ed.showPage (Page::sounds); ed.selectLane (slot); if (! ed.isPlaying()) ed.proc.previewLane (slot); }
}

void SpliceDrumPadEditor::FillView::mouseDrag (const juce::MouseEvent& e)
{
    if (erasing) { eraseCuts (e.getPosition()); return; }
    if (moveLayer >= 0) { moveCuts (e); return; }
    if (paintLayer < 0) return;
    const auto spot = find ({ e.x, row (paintLayer).getCentreY() });
    if (spot.zone != cells || spot.cell == lastPainted) return;
    const int steps = ed.proc.phraseSteps (firstLayer + paintLayer), a = juce::jmin (spot.cell, lastPainted), b = juce::jmax (spot.cell, lastPainted);
    lastPainted = spot.cell;
    ed.proc.edit ([&] (Project& p)
    {
        auto& l = p.fill().layers[(size_t) paintLayer];
        const auto plainOnes = plainCuts (true, steps, p.fill().length, p.fill().grid);
        for (int c = a; c <= juce::jmin (b, fillCells - 1); ++c)
            if (c % p.fill().grid == 0 && l.cuts[(size_t) c].vel == 0 && (c != b || b == spot.cell)) l.cuts[(size_t) c] = { 100, 1, plainOnes[(size_t) c].vel > 0 ? plainOnes[(size_t) c].part : (juce::int16) (c % steps), false };
    }, "cut");
}

SpliceDrumPadEditor::FillView::Cells SpliceDrumPadEditor::FillView::targets() const
{
    const auto& f = ed.proc.project().fill();
    Cells out {};
    for (int l = 0; l < maxLayers; ++l)
        for (int c = f.firstCell(); c < fillCells; ++c)
            if (f.layers[(size_t) l].cuts[(size_t) c].vel > 0 && (several() ? has (picked, l, c) : c == current && firstLayer + l == ed.selected)) put (out, l, c);
    return out;
}

void SpliceDrumPadEditor::FillView::startMove (Spot spot)
{
    ed.proc.endGroup();
    moveLayer = spot.layer; moveFrom = spot.cell; movedBy = movedLayers = 0; moveCopy = hasMoved = false;
    way = Way::open;
    moving = targets();
    pickedBefore = picked;
    for (int l = 0; l < maxLayers; ++l) beforeMove[(size_t) l] = ed.proc.project().fill().layers[(size_t) l].cuts;
}

void SpliceDrumPadEditor::FillView::eraseCuts (juce::Point<int> to)
{
    // the mouse can jump over several cells between two events
    Cells passed {};
    const auto& f = ed.proc.project().fill();
    const int n = juce::jmax (1, (int) erasedTo.getDistanceFrom (to) / 3);
    for (int i = 0; i <= n; ++i)
    {
        const auto s = find (erasedTo + (to - erasedTo) * i / n);
        if (s.zone == cells && f.layers[(size_t) s.layer].cuts[(size_t) s.cell].vel > 0) put (passed, s.layer, s.cell);
    }
    erasedTo = to;
    if (passed == Cells {}) return;
    ed.proc.edit ([&] (Project& p) { for (int l = 0; l < maxLayers; ++l) for (int c = 0; c < fillCells; ++c) if (has (passed, l, c)) p.fill().layers[(size_t) l].cuts[(size_t) c] = {}; }, "cuterase");
    ed.message ("Silent.  Hold the right button and drag for more, Undo brings them back.  Shift + right-click: repeats, backwards");
    for (int l = 0; l < maxLayers; ++l) picked[(size_t) l] &= ~passed[(size_t) l];
    ed.detail.repaint();
    repaint();
}

void SpliceDrumPadEditor::FillView::setStrength (int by)
{
    hasMoved = true;
    ed.proc.edit ([&] (Project& p)
    {
        for (int l = 0; l < maxLayers; ++l) for (int c = 0; c < fillCells; ++c)
            if (has (moving, l, c)) p.fill().layers[(size_t) l].cuts[(size_t) c].vel = (juce::uint8) juce::jlimit (1, 127, beforeMove[(size_t) l][(size_t) c].vel + by);
    }, "cutstrength");
    ed.message ("Strength " + juce::String (juce::jlimit (1, 127, beforeMove[(size_t) moveLayer][(size_t) moveFrom].vel + by)));
    ed.detail.repaint();
    repaint();
}

// Every step starts from the cuts as they were, so what the dragged ones pass over comes back
void SpliceDrumPadEditor::FillView::moveCuts (const juce::MouseEvent& e)
{
    if (way == Way::open)
    {
        const int dx = std::abs (e.getDistanceFromDragStartX()), dy = std::abs (e.getDistanceFromDragStartY());
        if (juce::jmax (dx, dy) < 5) return;
        way = dy > dx && ! startedCopy ? Way::upDown : Way::sideways;
        if (startedCopy && onlyThis)
        {
            moving = {}; put (moving, moveLayer, moveFrom);
            pickedBefore = moving;
        }
        if (way == Way::upDown) setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    if (way == Way::upDown) { setStrength (-e.getDistanceFromDragStartY()); return; }
    const int first = ed.proc.project().fill().firstCell();
    int lowest = fillCells, highest = -1;
    for (int l = 0; l < maxLayers; ++l) for (int c = first; c < fillCells; ++c) if (has (moving, l, c)) { lowest = juce::jmin (lowest, c); highest = juce::jmax (highest, c); }
    if (highest < 0) return;
    const int to = find ({ juce::jmax (e.x, headWidth), row (moveLayer).getCentreY() }).cell;
    const int by = juce::jlimit (first - lowest, fillCells - ed.proc.project().fill().grid - highest, to - moveFrom);       // all of them stay in the fill
    const bool copy = startedCopy || copyKey (e.mods);
    int down = movedLayers;
    if (startedCopy)
    {
        // the layer the mouse is at, if all of them find one with a sound there
        int nearest = 0;
        for (int l = 1; l < rows(); ++l) if (std::abs (row (l).getCentreY() - e.y) < std::abs (row (nearest).getCentreY() - e.y)) nearest = l;
        const int want = nearest - moveLayer;
        bool fits = true;
        for (int l = 0; l < maxLayers; ++l)
            if (moving[(size_t) l] != 0 && (l + want < 0 || l + want >= rows() || ed.proc.project().fill().layers[(size_t) (l + want)].sound.path.isEmpty())) fits = false;
        if (fits) down = want;
    }
    if (by == movedBy && down == movedLayers && ((by == 0 && down == 0) || copy == moveCopy)) return;
    movedBy = by; movedLayers = down; moveCopy = copy; hasMoved = true;
    ed.proc.edit ([&] (Project& p)
    {
        for (int l = 0; l < maxLayers; ++l)
        {
            auto& cuts = p.fill().layers[(size_t) l].cuts;
            cuts = beforeMove[(size_t) l];
            if (! copy) for (int c = first; c < fillCells; ++c) if (has (moving, l, c)) cuts[(size_t) c] = {};
        }
        for (int l = 0; l < maxLayers; ++l)
        {
            if (moving[(size_t) l] == 0) continue;
            const int steps = ed.proc.phraseSteps (firstLayer + l + down);
            for (int c = first; c < fillCells; ++c)
                if (has (moving, l, c))
                {
                    auto& x = p.fill().layers[(size_t) (l + down)].cuts[(size_t) (c + by)];
                    x = beforeMove[(size_t) l][(size_t) c];
                    if (down != 0 && steps > 0) x.part = (juce::int16) (x.part % steps);       // the other sample can be shorter
                }
        }
    }, "cutmove");
    current = moveFrom + by;
    anchorLayer = moveLayer + down; anchorCell = current;
    picked = {};
    for (int l = 0; l < maxLayers; ++l) for (int c = first; c < fillCells; ++c) if (has (pickedBefore, l, c) && has (moving, l, c)) put (picked, l + down, c + by);
    setMouseCursor (copy ? juce::MouseCursor::CopyingCursor : juce::MouseCursor::DraggingHandCursor);
    ed.message (copy ? "Copying" : "Moving.  Ctrl: a copy");
    ed.detail.repaint();
    repaint();
}

void SpliceDrumPadEditor::FillView::mouseUp (const juce::MouseEvent&)
{
    if (erasing) {}
    else if (moveLayer >= 0 && ! hasMoved)
    {
        if (pickOne) picked = {};
        if (pickOff)
        {
            put (picked, moveLayer, moveFrom, false);
            if (! several()) current = -1;
        }
    }
    else if (moveLayer >= 0 && (movedBy != 0 || movedLayers != 0 || way == Way::upDown))
    {
        if (movedLayers != 0) ed.selectLane (firstLayer + moveLayer + movedLayers);
        if (! ed.isPlaying()) ed.proc.previewLane (firstLayer + moveLayer + movedLayers, current);
    }
    pickOff = pickOne = erasing = false;
    paintLayer = moveLayer = -1;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    ed.proc.endGroup();
    ed.detail.repaint();
    repaint();
}

void SpliceDrumPadEditor::FillView::mouseDoubleClick (const juce::MouseEvent& e) { if (find (e.getPosition()).zone == cells && ! e.mods.isPopupMenu() && ! copyKey (e.mods) && ! e.mods.isShiftDown()) silence(); }

void SpliceDrumPadEditor::FillView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto spot = find (e.getPosition());
    if (spot.zone != cells || juce::exactlyEqual (w.deltaY, 0.0f)) return;
    const auto x = ed.proc.project().fill().layers[(size_t) spot.layer].cuts[(size_t) spot.cell];
    if (x.vel == 0) return;
    const int v = juce::jlimit (1, 127, x.vel + (w.deltaY > 0.0f ? 6 : -6));
    Cells which {};
    if (has (picked, spot.layer, spot.cell)) which = targets(); else put (which, spot.layer, spot.cell);
    ed.proc.edit ([&] (Project& p)
    {
        for (int l = 0; l < maxLayers; ++l) for (int c = 0; c < fillCells; ++c)
            if (has (which, l, c)) { auto& s = p.fill().layers[(size_t) l].cuts[(size_t) c].vel; s = (juce::uint8) juce::jlimit (1, 127, s + (w.deltaY > 0.0f ? 6 : -6)); }
    }, "cutwheel" + juce::String (spot.layer * 100 + spot.cell));
    ed.message ("Strength " + juce::String (v));
}

juce::String SpliceDrumPadEditor::FillView::getTooltip()
{
    const auto spot = find (getMouseXYRelative());
    switch (spot.zone)
    {
        case name:  return "Click: hear it and pick a sound for it.  Right-click: more";
        case star:  return "Favorite: the same star as in the list of sounds";
        case dice:  return "Another sound of the same kind";
        case shuffle: return "Shuffle: the same sample, its steps in a random order.  Every click is different";
        case reset: return "Back to the order before the shuffle.  If it was not shuffled: the sample as it was recorded";
        case mute:  return "Mute";
        case solo:  return "Solo";
        case cells: return ed.proc.project().fill().layers[(size_t) spot.layer].sound.loop
                             ? "Drag to the side: move it.  Ctrl + drag: a copy, also onto another layer.  Drag up or down: strength.  Right-click or right-drag: silent.  Ctrl or Shift + click: select several.  Click: select, then click the waveform below to choose the part that plays here.  Shift + right-click: repeats, backwards"
                             : "Click: play here.  Drag to the side: move it.  Ctrl + drag: a copy, also onto another layer.  Drag up or down: strength.  Right-click or right-drag: silent.  Ctrl or Shift + click: select several.  Shift + right-click: repeats, backwards";
        case add:   return "One more layer, up to " + juce::String (maxLayers) + ".  A sound can also be dragged here";
        case addDice: return "One more layer, with a random fill in it";
        case none:  break;
    }
    return {};
}

void SpliceDrumPadEditor::FillView::itemDropped (const SourceDetails& d)
{
    int l = find (d.localPosition).layer;
    dropLayer = -1;
    repaint();
    if (l < 0 && d.localPosition.y >= row (rows() - 1).getBottom()) l = ed.proc.addLayer();      // below the last one: another layer
    if (auto* s = ed.proc.library.find (d.description.toString().fromFirstOccurrenceOf ("sample:", false, false)); s != nullptr && l >= 0)
    {
        const auto copy = *s;
        ed.selectLane (firstLayer + l, false);
        ed.useSample (copy, firstLayer + l);
    }
}

void SpliceDrumPadEditor::FillView::silence()
{
    const auto which = targets();
    ed.proc.edit ([&] (Project& p) { for (int l = 0; l < maxLayers; ++l) for (int c = 0; c < fillCells; ++c) if (has (which, l, c)) p.fill().layers[(size_t) l].cuts[(size_t) c] = {}; });
    picked = {};
}

void SpliceDrumPadEditor::FillView::setPart (int part)
{
    auto now = ed.proc.project();
    if (selectedCut (now) == nullptr) { ed.message ("Click a cell of the fill first, then the part to play there"); return; }
    ed.proc.edit ([&] (Project& p) { auto* c = selectedCut (p); c->part = (juce::int16) part; if (c->vel == 0) { c->vel = 100; c->roll = 1; } });
    if (! ed.isPlaying()) ed.proc.previewLane (ed.selected, current);
}

void SpliceDrumPadEditor::FillView::cutMenu (int l, int c)
{
    juce::PopupMenu m;
    const auto x = ed.proc.project().fill().layers[(size_t) l].cuts[(size_t) c];
    const bool loop = ed.proc.project().fill().layers[(size_t) l].sound.loop;
    m.addSectionHeader ("Repeats inside this cell");
    for (int r : { 1, 2, 3, 4, 6, 8 }) m.addItem (r, r == 1 ? "1  (normal)" : juce::String (r), true, x.vel > 0 && x.roll == r);
    m.addSectionHeader ("Strength");
    for (int v : { 127, 100, 70, 40 }) m.addItem (1000 + v, v == 127 ? "Accent" : v == 100 ? "Normal" : v == 70 ? "Soft" : "Ghost", true, x.vel == v);
    m.addSeparator();
    m.addItem (20, "Backwards", true, x.vel > 0 && x.back);
    if (loop) m.addItem (21, "Same part as the cell before", c > ed.proc.project().fill().firstCell());
    m.addItem (22, "Silent", x.vel > 0);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, l, c] (int r)
    {
        if (r == 0) return;
        Cells which {};
        if (has (picked, l, c)) which = targets(); else put (which, l, c);
        const bool back = ! ed.proc.project().fill().layers[(size_t) l].cuts[(size_t) c].back;
        std::array<int, maxLayers> steps {};
        for (int k = 0; k < maxLayers; ++k) steps[(size_t) k] = ed.proc.phraseSteps (firstLayer + k);
        ed.proc.edit ([&] (Project& p)
        {
            for (int k = 0; k < maxLayers; ++k) for (int n = p.fill().firstCell(); n < fillCells; ++n)
            {
                if (! has (which, k, n)) continue;
                auto& cuts = p.fill().layers[(size_t) k].cuts;
                auto& s = cuts[(size_t) n];
                if (r == 22) { s = {}; continue; }
                if (s.vel == 0) { s = plainCuts (p.fill().layers[(size_t) k].sound.loop, steps[(size_t) k], p.fill().length, p.fill().grid)[(size_t) n]; s.vel = 100; }
                if (r > 1000) s.vel = (juce::uint8) (r - 1000);
                else if (r == 20) s.back = back;
                else if (r == 21) { if (n > p.fill().firstCell()) s.part = cuts[(size_t) (n - p.fill().grid)].part; }
                else s.roll = (juce::uint8) r;
            }
        });
        if (r != 22 && ! ed.isPlaying()) ed.proc.previewLane (firstLayer + l, c);
    });
}

void SpliceDrumPadEditor::FillView::chose (int l, const juce::String& done)
{
    if (l < 0) { ed.message ("There is room for " + juce::String (maxLayers) + " layers", true); return; }
    current = -1; clearPicked();
    refresh();
    ed.selectLane (firstLayer + l);
    ed.message (done);
}

void SpliceDrumPadEditor::FillView::copyLayer (int l)   { chose (ed.proc.duplicateLayer (l), "Layer " + juce::String (l + 1) + " is there twice now"); }
void SpliceDrumPadEditor::FillView::removeLayer (int l) { chose (ed.proc.removeLayer (l), "Layer " + juce::String (l + 1) + " removed. Undo brings it back."); }

void SpliceDrumPadEditor::FillView::layerMenu (int l)
{
    juce::PopupMenu m, kinds, others;
    const auto s = ed.proc.project().fill().layers[(size_t) l].sound;
    for (int k = 0; k < numKinds; ++k) kinds.addItem (100 + k, kindName ((Kind) k), true, (int) s.kind == k);
    m.addSubMenu ("Kind (what the dice pick)", kinds);
    m.addItem (3, "Copy layer", rows() < maxLayers);
    for (int k = 0; k < numFills; ++k) if (k != ed.proc.project().currentFill) others.addItem (10 + k, "Fill " + juce::String (k + 1));
    m.addSubMenu ("Copy to", others, s.path.isNotEmpty());
    m.addItem (4, "Remove layer");
    m.addItem (1, "Remove sound", s.path.isNotEmpty());
    m.addSeparator();
    m.addItem (2, "Show file in folder", s.path.isNotEmpty());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, l] (int r)
    {
        if (r == 3) { copyLayer (l); return; }
        if (r == 4) { removeLayer (l); return; }
        if (r >= 10 && r < 10 + numFills)
        {
            const int at = ed.proc.copyLayerTo (l, r - 10);
            ed.message (at < 0 ? "Fill " + juce::String (r - 9) + " is full" : "Copied to Fill " + juce::String (r - 9) + ", layer " + juce::String (at + 1), at < 0);
            return;
        }
        const auto i = (size_t) l;
        if (r == 0) return;
        if (r == 2) { juce::File (ed.proc.project().fill().layers[i].sound.path).revealToUser(); return; }
        ed.proc.edit ([&] (Project& p) { if (r == 1) p.fill().layers[i] = {}; else p.fill().layers[i].sound.kind = (Kind) (r - 100); });
        ed.browser.refresh();
    });
}

void SpliceDrumPadEditor::FillView::addLayer() { chose (ed.proc.addLayer(), "Pick a sound for the new layer"); }

// What a dice in an "Add layer" row says
static void sayAdded (SpliceDrumPadEditor& ed, int slot)
{
    if (slot == -1) { ed.message ("There is no room for more", true); return; }
    if (slot < 0) { ed.message ("No sound to pick from. Check the folder and \"Favorites only\".", true); return; }
    ed.selectLane (slot);
    ed.message ("Added: " + niceName (ed.laneCopy().path));
    if (! ed.isPlaying()) ed.proc.previewLane (slot);
    ed.browser.refresh();
}

void SpliceDrumPadEditor::FillView::addRandom()
{
    current = -1; clearPicked();
    const int slot = ed.proc.addRandom (1, ed.browser.favourites.getToggleState(), ed.browser.dry.getToggleState());
    refresh();
    sayAdded (ed, slot);
}

static void paintAddRow (juce::Graphics& g, juce::Rectangle<int> r, juce::Rectangle<int> dice, bool drop)
{
    const auto b = r.reduced (6, 2).toFloat();
    g.setColour (drop ? C::warm.withAlpha (0.25f) : C::bg.withAlpha (0.35f));
    g.fillRoundedRectangle (b, 5.0f);
    juce::Path p, dashed;
    p.addRoundedRectangle (b.reduced (0.5f), 5.0f);
    const float dash[] = { 4.0f, 4.0f };
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, p, dash, 2);
    g.setColour (C::dim.withAlpha (0.55f));
    g.fillPath (dashed);
    g.setColour (C::text.withAlpha (0.85f));
    g.setFont (font (13.0f, true));
    g.drawText ("+  Add layer", r.withTrimmedLeft (20).withRight (dice.getX() - 4), juce::Justification::centredLeft, true);
    g.setColour (C::panelHi);
    g.fillRoundedRectangle (dice.toFloat(), 4.0f);
    g.setColour (C::text.withAlpha (0.8f));
    drawDice (g, dice.toFloat());
}

// ---- cymbals, risers --------------------------------------------------------
SpliceDrumPadEditor::CornerView::CornerView (SpliceDrumPadEditor& e, int c) : ed (e), corner (c)
{
    for (juce::Component* x : { (juce::Component*) &withFill, (juce::Component*) &everyLabel, (juce::Component*) &barsLabel, (juce::Component*) &copyRow, (juce::Component*) &removeRow }) addAndMakeVisible (x);
    for (int bars : { 1, 2, 4, 8, 16 })
    {
        auto* b = every.add (new juce::TextButton (juce::String (bars)));
        addAndMakeVisible (b);
        b->setTooltip ("In every " + (bars == 1 ? juce::String() : bars == 2 ? juce::String ("2nd ") : juce::String (bars) + "th ") + "bar, counted from the start of the song");
        b->onClick = [this, bars] { ed.proc.edit ([&] (Project& p) { p.corners[(size_t) corner].every = bars; }); };
    }
    everyLabel.setText ("every", juce::dontSendNotification);
    barsLabel.setText ("bars", juce::dontSendNotification);
    for (auto* l : { &everyLabel, &barsLabel }) l->setFont (font (12.5f));
    withFill.setTooltip ("On: the bar is the one right after the fill, as often as the fill on its page is set to come.");
    withFill.onClick = [this] { const bool b = withFill.getToggleState(); ed.proc.edit ([&] (Project& p) { p.corners[(size_t) corner].withFill = b; }); };
    copyRow.setTooltip ("The selected layer once more, with its sound, settings and steps");
    removeRow.setTooltip ("Takes the selected layer away");
    copyRow.onClick = [this] { const int r = rowOf (ed.selected); chose (ed.proc.duplicateRow (corner, r), "Layer " + juce::String (r + 1) + " is there twice now"); };
    removeRow.onClick = [this] { const int r = rowOf (ed.selected); chose (ed.proc.removeRow (corner, r), "Layer " + juce::String (r + 1) + " removed. Undo brings it back."); };
}

void SpliceDrumPadEditor::CornerView::chose (int r, const juce::String& done)
{
    if (r < 0) { ed.message ("There is room for " + juce::String (maxRows) + " layers", true); return; }
    ed.selectLane (slot (r));
    ed.message (done);
}

void SpliceDrumPadEditor::CornerView::addRow() { chose (ed.proc.addRow (corner), "Pick a sound for the new layer"); }
void SpliceDrumPadEditor::CornerView::addRandom() { sayAdded (ed, ed.proc.addRandom (corner + 2, ed.browser.favourites.getToggleState(), ed.browser.dry.getToggleState())); }

void SpliceDrumPadEditor::CornerView::refresh()
{
    const auto& k = data();
    withFill.setToggleState (k.withFill, juce::dontSendNotification);
    for (int i = 0; i < every.size(); ++i) { every[i]->setToggleState (k.every == 1 << i, juce::dontSendNotification); every[i]->setEnabled (! k.withFill && ! byNote()); }
    for (auto* l : { &everyLabel, &barsLabel }) l->setEnabled (! k.withFill && ! byNote());
    withFill.setEnabled (! byNote());
    copyRow.setEnabled (rows() < maxRows);
    removeRow.setEnabled (rows() > 1 || ! k.empty());
    repaint();
}

void SpliceDrumPadEditor::CornerView::resized()
{
    auto r = getLocalBounds().reduced (10, 6);
    auto a = r.removeFromTop (26);
    everyLabel.setBounds (a.removeFromLeft (44));
    for (auto* b : every) { b->setBounds (a.removeFromLeft (28)); a.removeFromLeft (3); }
    barsLabel.setBounds (a.removeFromLeft (44));
    a.removeFromLeft (14);
    withFill.setBounds (a.removeFromLeft (160));
    a = r.removeFromBottom (24);
    copyRow.setBounds (a.removeFromLeft (92)); a.removeFromLeft (4);
    removeRow.setBounds (a.removeFromLeft (76));
    note = a.reduced (8, 0);
}

juce::Rectangle<int> SpliceDrumPadEditor::CornerView::row (int r) const
{
    const int top = headerHeight + rulerHeight, h = juce::jlimit (22, 60, (getHeight() - top - footerHeight - 4) / (rows() + (hasAddRow() ? 1 : 0)));
    return { 0, top + r * h, getWidth(), h };
}

juce::Rectangle<int> SpliceDrumPadEditor::CornerView::icon (int r, Zone z) const
{
    const int i = z == solo ? 0 : z == mute ? 1 : z == dice || z == addDice ? 2 : 3, w = 21;
    return juce::Rectangle<int> (0, 0, w, juce::jmin (20, row (r).getHeight() - 2)).withCentre ({ headWidth - 20 - i * (w + 3), row (r).getCentreY() });
}

juce::Rectangle<float> SpliceDrumPadEditor::CornerView::cell (int r, int c) const
{
    const float w = (float) (getWidth() - headWidth - 10) / (float) cornerCells;
    return { (float) headWidth + (float) c * w, (float) row (r).getY() + 2.0f, w, (float) row (r).getHeight() - 4.0f };
}

SpliceDrumPadEditor::CornerView::Spot SpliceDrumPadEditor::CornerView::find (juce::Point<int> p) const
{
    if (hasAddRow() && row (rows()).contains (p)) return { -1, icon (rows(), addDice).expanded (3, 4).contains (p) ? addDice : add, -1 };
    for (int i = 0; i < rows(); ++i)
        if (row (i).contains (p))
        {
            for (auto z : { star, dice, mute, solo }) if (icon (i, z).expanded (1, 4).contains (p)) return { i, z, -1 };
            if (p.x < headWidth) return { i, name, -1 };
            return { i, cells, juce::jlimit (0, cornerCells - 1, (int) (((float) p.x - cell (i, 0).getX()) / cell (i, 0).getWidth())) };
        }
    return {};
}

void SpliceDrumPadEditor::CornerView::paint (juce::Graphics& g)
{
    g.setColour (C::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    const auto& k = data();
    const auto snap = ed.proc.getSnapshot();
    g.setColour (C::dim);
    g.setFont (font (11.0f));
    g.drawFittedText (byNote() ? "\"Only on MIDI\" is on: the last step is the end of the note, wherever that is" : corner == 1 ? "A riser starts earlier and ends with the step that is on, the last one is the bar line" : "A cymbal rings on to its end", note, juce::Justification::centredRight, 2);
    for (int c = 0; c < cornerCells; c += 4)
        g.drawText (corner == 1 ? juce::String (4 - c / 4) + (c == 12 ? " beat to go" : " beats to go") : c == 0 ? juce::String ("bar line") : "beat " + juce::String (c / 4 + 1), cell (0, c).withY ((float) headerHeight).withHeight ((float) rulerHeight).withWidth (80.0f).translated (3.0f, 0.0f), juce::Justification::centredLeft);
    const int playing = ed.proc.playingCorner (corner);
    for (int i = 0; i < rows(); ++i)
    {
        const auto& a = k.rows[(size_t) i];
        const auto& s = a.sound;
        const auto r = row (i);
        const auto col = kindColour (s.kind);
        const bool heard = snap->audible (slot (i)), missing = ed.proc.isMissing (slot (i));
        if (slot (i) == ed.selected || i == dropRow)
        {
            g.setColour (i == dropRow ? C::warm.withAlpha (0.25f) : C::accent.withAlpha (0.16f));
            g.fillRect (r.reduced (3, 0));
        }
        auto head = r.withWidth (icon (i, star).getX() - 4).withTrimmedLeft (8);
        g.setColour (col.withAlpha (0.45f + 0.55f * light[(size_t) i]));
        g.fillRoundedRectangle (head.removeFromLeft (5).toFloat().reduced (0.0f, 5.0f), 2.0f);
        head.removeFromLeft (7);
        g.setColour (heard ? C::text : C::dim);
        g.setFont (font (13.0f, true));
        const bool flat = r.getHeight() < 34;
        if (flat) g.drawText (juce::String (i + 1), head.removeFromLeft (16), juce::Justification::centredLeft, true);
        else g.drawText ("Layer " + juce::String (i + 1) + (s.path.isEmpty() ? "" : "  " + juce::String (kindName (s.kind))), head.removeFromTop (r.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
        g.setColour (missing ? C::error : C::dim);
        g.setFont (font (11.0f));
        g.drawText (missing ? "File not found" : s.path.isEmpty() ? "click, then pick a sound" : niceName (s.path), head, flat ? juce::Justification::centredLeft : juce::Justification::topLeft, true);
        if (s.path.isNotEmpty()) drawStar (g, icon (i, star).toFloat().withSizeKeepingCentre (16.0f, 16.0f), ed.proc.library.isFavourite (s.path));
        for (auto z : { dice, mute, solo })
        {
            const auto b = icon (i, z).toFloat();
            const bool lit = z == mute ? s.mute : z == solo && s.solo;
            g.setColour (lit ? (z == mute ? C::error : C::accent) : C::panelHi);
            g.fillRoundedRectangle (b, 4.0f);
            g.setColour (lit ? C::bg : C::text.withAlpha (0.8f));
            if (z == dice) drawDice (g, b);
            else { g.setFont (font (12.0f, true)); g.drawText (z == mute ? "M" : "S", b, juce::Justification::centred); }
        }
        const auto lit = heard ? col : col.withSaturation (0.15f).darker (0.4f);
        for (int c = 0; c < cornerCells; ++c)
        {
            const auto b = cell (i, c).reduced (1.5f, 1.0f);
            const float v = (float) a.steps[(size_t) c] / 127.0f;
            g.setColour ((c / 4) % 2 == 0 ? C::panelHi : C::panelHi.darker (0.18f));
            g.fillRoundedRectangle (b, 3.0f);
            if (v > 0.0f && s.path.isNotEmpty())
            {
                g.setColour (lit.withAlpha (0.25f));
                g.fillRoundedRectangle (b, 3.0f);
                g.setColour (lit.withMultipliedBrightness (0.75f + 0.25f * v));
                if (corner == 0) g.fillRoundedRectangle (b.withTrimmedTop (b.getHeight() * (1.0f - v)), 3.0f);
                else                                            // a wedge that rises
                {
                    juce::Path p;
                    const float h = b.getHeight() * v;
                    p.addTriangle (b.getX() + 1.0f, b.getBottom() - 1.0f, b.getRight() - 4.0f, b.getBottom() - 1.0f, b.getRight() - 4.0f, b.getBottom() - h + 1.0f);
                    g.fillPath (p);
                    g.fillRect (b.getRight() - 3.0f, b.getBottom() - h, 3.0f, h);
                }
            }
            if (c == playing) { g.setColour (juce::Colours::white.withAlpha (0.28f)); g.fillRoundedRectangle (b, 3.0f); }
        }
    }
    if (hasAddRow()) paintAddRow (g, row (rows()), icon (rows(), addDice), dropRow == rows());
    g.setColour (C::warm);
    g.fillRect (corner == 1 ? cell (0, cornerCells - 1).getRight() + 0.5f : (float) headWidth - 3.0f, (float) headerHeight + 4.0f, 2.5f, (float) (row (rows() - 1).getBottom() - headerHeight) - 4.0f);
}

void SpliceDrumPadEditor::CornerView::mouseDown (const juce::MouseEvent& e)
{
    const auto spot = find (e.getPosition());
    doing = Doing::nothing;
    if (spot.zone == add) { addRow(); return; }
    if (spot.zone == addDice) { addRandom(); return; }
    if (spot.row < 0) return;
    const int sl = slot (spot.row);
    const auto a = data().rows[(size_t) spot.row];
    const bool cellOfSound = spot.zone == cells && a.sound.path.isNotEmpty();
    if (e.mods.isPopupMenu() && ! cellOfSound) { ed.selectLane (sl); rowMenu (spot.row); return; }
    if (cellOfSound)
    {
        ed.selectLane (sl);
        ed.proc.endGroup();
        heldRow = spot.row; heldCell = spot.cell; heldVel = a.steps[(size_t) spot.cell];
        if (e.mods.isPopupMenu()) { doing = Doing::erasing; if (heldVel > 0) setStep (heldRow, heldCell, 0); return; }
        if (copyKey (e.mods) && heldVel > 0) { doing = Doing::copying; copyRowTo = heldRow; copyCellTo = heldCell; beforeCopy = data(); return; }
        if (heldVel > 0) { doing = Doing::holding; return; }
        doing = Doing::painting;
        setStep (heldRow, heldCell, 100);
        if (! ed.isPlaying()) ed.proc.previewLane (sl, heldCell);
        return;
    }
    if (spot.zone == star) { if (a.sound.path.isNotEmpty()) ed.proc.library.toggleFavourite (a.sound.path); }
    else if (spot.zone == mute) ed.proc.edit ([sl] (Project& p) { auto& s = p.at (sl); s.mute = ! s.mute; });
    else if (spot.zone == solo) ed.proc.edit ([sl] (Project& p) { auto& s = p.at (sl); s.solo = ! s.solo; });
    else if (spot.zone == dice)
    {
        ed.selectLane (sl);
        if (ed.proc.randomise (sl, ed.browser.favourites.getToggleState(), ed.browser.dry.getToggleState()) == 0) ed.message ("No other sound of this kind to pick from", true);
        else if (! ed.isPlaying()) ed.proc.previewLane (sl);
        ed.browser.refresh();
    }
    else { ed.showPage (Page::sounds); ed.selectLane (sl); if (a.sound.path.isEmpty()) ed.message ("Pick a sound in the list, or drag it here"); else if (! ed.isPlaying()) ed.proc.previewLane (sl); }
}

void SpliceDrumPadEditor::CornerView::mouseDrag (const juce::MouseEvent& e)
{
    if (doing == Doing::nothing) return;
    if (doing == Doing::holding)
    {
        const int x = std::abs (e.getDistanceFromDragStartX()), y = std::abs (e.getDistanceFromDragStartY());
        if (juce::jmax (x, y) < 5) return;
        doing = y > x ? Doing::strength : Doing::moving;
    }
    if (doing == Doing::strength)
    {
        const int v = juce::jlimit (1, 127, heldVel - e.getDistanceFromDragStartY());
        setStep (heldRow, heldCell, v);
        ed.message ("Strength " + juce::String (v));
        return;
    }
    const int to = juce::jlimit (0, cornerCells - 1, (int) std::floor ((e.position.x - cell (0, 0).getX()) / cell (0, 0).getWidth()));
    if (doing == Doing::copying)
    {
        int r = copyRowTo, nearest = 0;
        for (int i = 1; i < rows(); ++i) if (std::abs (row (i).getCentreY() - e.y) < std::abs (row (nearest).getCentreY() - e.y)) nearest = i;
        if (data().rows[(size_t) nearest].sound.path.isNotEmpty()) r = nearest;
        if (r == copyRowTo && to == copyCellTo) return;
        copyRowTo = r; copyCellTo = to;
        ed.proc.edit ([&] (Project& p)
        {
            auto& all = p.corners[(size_t) corner].rows;
            for (size_t i = 0; i < all.size(); ++i) all[i].steps = beforeCopy.rows[i].steps;       // what it passed over comes back
            all[(size_t) r].steps[(size_t) to] = beforeCopy.rows[(size_t) heldRow].steps[(size_t) heldCell];
        }, "corner");
        setMouseCursor (juce::MouseCursor::CopyingCursor);
        ed.message ("Copying");
        return;
    }
    if (to == heldCell) return;
    ed.proc.edit ([&] (Project& p)
    {
        auto& steps = p.corners[(size_t) corner].rows[(size_t) heldRow].steps;
        if (doing == Doing::moving)
        {
            if (steps[(size_t) to] > 0) return;                 // not over another one
            std::swap (steps[(size_t) to], steps[(size_t) heldCell]);
            heldCell = to;
            return;
        }
        for (int c = juce::jmin (to, heldCell); c <= juce::jmax (to, heldCell); ++c)
            if (doing == Doing::erasing) steps[(size_t) c] = 0; else if (steps[(size_t) c] == 0) steps[(size_t) c] = 100;
        heldCell = to;
    }, "corner");
}

void SpliceDrumPadEditor::CornerView::mouseUp (const juce::MouseEvent&)
{
    if (doing == Doing::holding) setStep (heldRow, heldCell, 0);        // only a click: off
    if (doing == Doing::copying && (copyRowTo != heldRow || copyCellTo != heldCell))
    {
        ed.selectLane (slot (copyRowTo));
        if (! ed.isPlaying()) ed.proc.previewLane (slot (copyRowTo), copyCellTo);
    }
    setMouseCursor (juce::MouseCursor::NormalCursor);
    doing = Doing::nothing;
    ed.proc.endGroup();
}

void SpliceDrumPadEditor::CornerView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto spot = find (e.getPosition());
    if (spot.zone != cells || juce::exactlyEqual (w.deltaY, 0.0f)) return;
    const int now = data().rows[(size_t) spot.row].steps[(size_t) spot.cell];
    if (now == 0) return;
    const int v = juce::jlimit (1, 127, now + (w.deltaY > 0.0f ? 6 : -6));
    setStep (spot.row, spot.cell, v);
    ed.message ("Strength " + juce::String (v));
}

juce::String SpliceDrumPadEditor::CornerView::getTooltip()
{
    switch (find (getMouseXYRelative()).zone)
    {
        case name:  return "Click: hear it and pick a sound for it.  Right-click: more";
        case star:  return "Favorite: the same star as in the list of sounds";
        case dice:  return "Another sound of the same kind";
        case mute:  return "Mute";
        case solo:  return "Solo";
        case cells: return juce::String (corner == 1 ? "Where the riser ends: with this step, the last one is the bar line." : "Where the cymbal starts.") + "  Click: on, off.  Drag up or down: strength.  Drag to the side: move it.  Ctrl + drag: a copy, also onto another layer.  Right-click or right-drag: off";
        case add:   return "One more layer.  A sound can also be dragged here";
        case addDice: return "One more layer, with a random sound in it";
        case none:  break;
    }
    return {};
}

void SpliceDrumPadEditor::CornerView::itemDropped (const SourceDetails& d)
{
    int r = find (d.localPosition).row;
    dropRow = -1;
    repaint();
    if (r < 0 && d.localPosition.y >= row (rows() - 1).getBottom()) r = ed.proc.addRow (corner);
    if (auto* s = ed.proc.library.find (d.description.toString().fromFirstOccurrenceOf ("sample:", false, false)); s != nullptr && r >= 0)
    {
        const auto copy = *s;
        ed.selectLane (slot (r), false);
        ed.useSample (copy, slot (r));
    }
}

void SpliceDrumPadEditor::CornerView::rowMenu (int r)
{
    juce::PopupMenu m;
    const auto path = data().rows[(size_t) r].sound.path;
    m.addItem (1, "Copy layer", rows() < maxRows);
    m.addItem (2, "Remove layer");
    m.addSeparator();
    m.addItem (3, "Show file in folder", path.isNotEmpty());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, r, path] (int x)
    {
        if (x == 1 || x == 2) { ed.selectLane (slot (r)); (x == 1 ? copyRow : removeRow).onClick(); }
        else if (x == 3) juce::File (path).revealToUser();
    });
}

// ---- detail -----------------------------------------------------------------
SpliceDrumPadEditor::Detail::Detail (SpliceDrumPadEditor& e) : ed (e)
{
    link (volume, "Volume", -40, 12, 0.1, 0, &Lane::volume);
    link (pan, "Pan", -1, 1, 0.01, 0, &Lane::pan);
    link (pitch, "Pitch", -24, 24, 0.1, 0, &Lane::pitch);
    link (start, "Start", 0, 0.95, 0.001, 0, &Lane::start);
    link (length, "Length", 0, 1, 0.001, 1, &Lane::length);
    volume.slider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
    pan.slider.textFromValueFunction = [] (double v) { return std::abs (v) < 0.005 ? juce::String ("C") : juce::String (juce::roundToInt (std::abs (v) * 100)) + (v < 0 ? " L" : " R"); };
    pitch.slider.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " st"; };
    start.slider.textFromValueFunction = [] (double v) { return juce::String (v * 100, 1) + " %"; };
    length.slider.textFromValueFunction = [] (double v) { return v >= 0.999 ? juce::String ("Full") : juce::String (juce::roundToInt (lengthToSeconds ((float) v) * 1000)) + " ms"; };
    length.slider.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("f") ? 1.0 : (double) secondsToLength (t.getDoubleValue() / 1000.0); };
    start.slider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0; };
    pan.slider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0 * (t.containsIgnoreCase ("l") ? -1.0 : 1.0); };
    for (auto* k : { &volume, &pan, &pitch, &start, &length }) k->slider.updateText();
    for (auto* b : { &dry, &full, &reverse, &asLoop, &loopLength }) addAndMakeVisible (*b);
    dry.setTooltip ("Cuts the sound to 90 ms with a fade: tight and dry. Fine-tune with Length.");
    dry.onClick = [this] { const int l = ed.selected; ed.proc.edit ([l] (Project& p) { p.at (l).length = secondsToLength (0.09); }); if (! ed.isPlaying()) ed.proc.previewLane (ed.selected); };
    full.onClick = [this] { const int l = ed.selected; ed.proc.edit ([l] (Project& p) { p.at (l).length = 1.0f; }); };
    reverse.onClick = [this] { const int l = ed.selected; ed.proc.edit ([l] (Project& p) { p.at (l).reverse = ! p.at (l).reverse; }); };
    asLoop.setTooltip ("On: the sound is a loop, stretched to the tempo. Every step plays its own part of it.");
    asLoop.onClick = [this] { ed.proc.setLoop (ed.selected, ! ed.laneCopy().loop); };
    loopLength.setTooltip ("How long the loop is. Change it if the loop runs too fast or too slow.");
    loopLength.onClick = [this]
    {
        juce::PopupMenu m;
        const int now = ed.laneCopy().loopSteps;
        m.addItem (1, "Automatic", true, now == 0);
        for (int s : { 4, 8, 16, 32, 64, 128 }) m.addItem (100 + s, s < 16 ? juce::String (s / 4) + (s == 4 ? " beat" : " beats") : juce::String (s / 16) + (s == 16 ? " bar" : " bars"), true, now == s);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (loopLength), [this] (int r)
        { if (r > 0) { const int l = ed.selected; ed.proc.edit ([&] (Project& p) { p.at (l).loopSteps = r == 1 ? 0 : r - 100; }); } });
    };
}

void SpliceDrumPadEditor::Detail::link (Knob& k, const juce::String& name, double min, double max, double step, double reset, float Lane::* field)
{
    addAndMakeVisible (k);
    k.label.setText (name, juce::dontSendNotification);
    k.label.setFont (font (12.0f));
    k.slider.setRange (min, max, step);
    k.slider.setDoubleClickReturnValue (true, reset);
    k.slider.onDragStart = [this] { ed.proc.endGroup(); };
    k.slider.onDragEnd = [this] { ed.proc.endGroup(); if (! ed.isPlaying()) ed.proc.previewLane (ed.selected); };
    k.slider.onValueChange = [this, &k, field, name]
    {
        if (updating) return;
        const int l = ed.selected;
        ed.proc.edit ([&] (Project& p) { p.at (l).*field = (float) k.slider.getValue(); }, name + juce::String (ed.selected));
    };
}

void SpliceDrumPadEditor::Detail::refresh()
{
    const juce::ScopedValueSetter<bool> sv (updating, true);
    const auto l = ed.laneCopy();
    volume.slider.setValue (l.volume, juce::dontSendNotification);
    pan.slider.setValue (l.pan, juce::dontSendNotification);
    pitch.slider.setValue (l.pitch, juce::dontSendNotification);
    start.slider.setValue (l.start, juce::dontSendNotification);
    length.slider.setValue (l.length, juce::dontSendNotification);
    reverse.setToggleState (l.reverse, juce::dontSendNotification);
    asLoop.setToggleState (l.loop, juce::dontSendNotification);
    const auto snap = ed.proc.getSnapshot();
    const auto lp = snap->loops[(size_t) ed.selected];
    loopLength.setVisible (l.loop);
    asLoop.setVisible (! isCorner (ed.selected));
    if (lp != nullptr) loopLength.setButtonText ("Loop: " + (lp->steps % 16 == 0 ? juce::String (lp->steps / 16) + (lp->steps == 16 ? " bar" : " bars") : juce::String (lp->steps / 4.0, lp->steps % 4 == 0 ? 0 : 1) + " beats"));
    const auto smp = snap->samples[(size_t) ed.selected];
    if (smp != shapeOf || shape.isEmpty())
    {
        shapeOf = smp;
        shape.clear();
        if (smp != nullptr)
        {
            const int n = smp->audio.getNumSamples(), cols = 600;
            const float peak = juce::jmax (0.001f, smp->audio.getMagnitude (0, n));
            shape.startNewSubPath (0, 0);
            std::vector<float> m;
            for (int i = 0; i < cols; ++i)
            {
                const int a = (int) ((juce::int64) n * i / cols), b = juce::jmax (a + 1, (int) ((juce::int64) n * (i + 1) / cols));
                m.push_back (juce::jmax (0.004f, smp->audio.getMagnitude (a, juce::jmin (b, n) - a) / peak));
            }
            for (int i = 0; i < cols; ++i) shape.lineTo ((float) i / cols, -m[(size_t) i]);
            for (int i = cols; --i >= 0;) shape.lineTo ((float) i / cols, m[(size_t) i]);
            shape.closeSubPath();
        }
    }
    repaint();
}

void SpliceDrumPadEditor::Detail::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto knobs = r.removeFromRight (5 * 72);
    for (auto* k : { &volume, &pan, &pitch, &start, &length }) k->setBounds (knobs.removeFromLeft (72).withSizeKeepingCentre (70, juce::jmin (knobs.getHeight(), 92)));
    r.removeFromRight (10);
    auto b = r.removeFromBottom (24);
    const int w = juce::jmin (100, (b.getWidth() - 16) / 5);
    for (auto* x : { &dry, &full, &reverse, &asLoop, &loopLength }) { x->setBounds (b.removeFromLeft (w)); b.removeFromLeft (4); }
    r.removeFromBottom (6);
    r.removeFromTop (18);
    wave = r;
}

void SpliceDrumPadEditor::Detail::paint (juce::Graphics& g)
{
    g.setColour (C::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    const auto l = ed.laneCopy();
    const auto col = kindColour (l.kind);
    g.setColour (col);
    g.setFont (font (13.0f, true));
    g.drawText (juce::String (kindName (l.kind)) + "   " + niceName (l.path), wave.withY (6).withHeight (18), juce::Justification::centredLeft, true);
    g.setColour (C::bg);
    g.fillRoundedRectangle (wave.toFloat(), 4.0f);
    if (shapeOf == nullptr) return;
    auto w = wave.toFloat().reduced (4.0f, 3.0f);
    const double secs = shapeOf->audio.getNumSamples() / shapeOf->rate;
    float from = l.start;
    float to = l.loop ? 1.0f : juce::jmin (1.0f, (float) (from + lengthToSeconds (l.length) * std::pow (2.0, l.pitch / 12.0) / secs));
    if (isCorner (ed.selected) && cornerOf (ed.selected) == 1)
    {
        const auto x = riseOf (*ed.proc.getSnapshot(), ed.selected);
        from = (float) (x.from / shapeOf->audio.getNumSamples());
        to = (float) (x.to / shapeOf->audio.getNumSamples());
    }
    const auto t = juce::AffineTransform::scale (w.getWidth(), w.getHeight() * 0.48f).translated (w.getX(), w.getCentreY());
    g.setColour (col.withAlpha (0.25f));
    g.fillPath (shape, t);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (juce::Rectangle<float> (w.getX() + from * w.getWidth(), w.getY(), juce::jmax (1.0f, (to - from) * w.getWidth()), w.getHeight()).toNearestInt());
        g.setColour (col);
        g.fillPath (shape, t);
    }
    if (! isLayer (ed.selected) || ! l.loop) return;
    const int steps = ed.proc.loopStepsOf (ed.selected);
    auto part = [&] (int i) { return w.withX (w.getX() + w.getWidth() * i / steps).withWidth (w.getWidth() / steps); };
    if (steps <= 64) for (int i = 1; i < steps; ++i) { g.setColour (C::text.withAlpha (i % 4 == 0 ? 0.35f : 0.12f)); g.fillRect (part (i).withWidth (1.0f)); }
    auto q = ed.proc.project();
    if (auto* c = ed.fill.selectedCut (q); c != nullptr && c->vel > 0)
    {
        const int at = (c->part + juce::roundToInt (l.start * steps)) % steps, wide = juce::jmin (q.fill().grid == 2 && c->roll == 1 ? 2 : 1, steps - at);
        const auto r = part (at).withWidth (part (at).getWidth() * (float) wide);
        g.setColour (C::warm.withAlpha (0.3f));
        g.fillRect (r);
        g.setColour (C::warm);
        g.drawRect (r, 1.5f);
    }
}

void SpliceDrumPadEditor::Detail::mouseDown (const juce::MouseEvent& e)
{
    if (! isLayer (ed.selected) || ! ed.laneCopy().loop || ! wave.contains (e.getPosition())) return;
    const auto w = wave.toFloat().reduced (4.0f, 3.0f);
    const int steps = ed.proc.loopStepsOf (ed.selected), at = juce::jlimit (0, steps - 1, (int) ((e.position.x - w.getX()) * (float) steps / w.getWidth()));
    ed.fill.setPart (((at - juce::roundToInt (ed.laneCopy().start * steps)) % steps + steps) % steps);
}

// ---- dragging into the DAW --------------------------------------------------
void SpliceDrumPadEditor::DragChip::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (isMouseOver() ? C::warm.withAlpha (0.28f) : C::warm.withAlpha (0.14f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (C::warm.withAlpha (0.8f));
    g.drawRoundedRectangle (r, 5.0f, 1.2f);
    for (int y = 0; y < 3; ++y) for (int x = 0; x < 2; ++x) g.fillEllipse (10.0f + x * 5.0f, r.getCentreY() - 6.5f + y * 5.0f, 2.6f, 2.6f);
    auto t = getLocalBounds().withTrimmedLeft (26);
    g.setColour (C::text);
    g.setFont (font (13.5f, true));
    g.drawText (text, t.removeFromTop (getHeight() / 2 + 1), juce::Justification::bottomLeft);
    g.setColour (C::dim);
    g.setFont (font (11.0f));
    g.drawText (sub, t, juce::Justification::topLeft);
}

void SpliceDrumPadEditor::DragChip::mouseDrag (const juce::MouseEvent& e)
{
    if (busy || e.getDistanceFromDragStart() < 6) return;
    busy = true;
    if (placesItself && placesItself()) { placing = true; return; }
    const auto files = make();
    if (files.isEmpty()) { if (failed) failed ("Nothing to export: this pattern makes no sound yet"); return; }
    juce::Component::SafePointer<DragChip> safe (this);
    juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this, [safe] { if (safe != nullptr && safe->dropped) safe->dropped(); });
}

void SpliceDrumPadEditor::DragChip::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (placing, false) || ! place) return;
    if (! getTopLevelComponent()->getScreenBounds().contains (e.getScreenPosition())) place();
}

// ---- editor -----------------------------------------------------------------
SpliceDrumPadEditor::SpliceDrumPadEditor (SpliceDrumPadProcessor& p) : AudioProcessorEditor (&p), proc (p), browser (*this), presets (*this, p.presets), patternPresets (*this, p.patternPresets), fillPresets (*this, p.fillPresets), grid (*this), fill (*this), cymbals (*this, 0), risers (*this, 1), detail (*this)
{
    const auto last = proc.view;                                // the window opens the way it was closed
    selected = inRange (last.slot[0]);
    setLookAndFeel (&look);
    for (juce::Component* c : { (juce::Component*) &browser, (juce::Component*) &soundsTab, (juce::Component*) &presetsTab, (juce::Component*) &patternsTab, (juce::Component*) &grid, (juce::Component*) &detail, (juce::Component*) &play, (juce::Component*) &undo, (juce::Component*) &redo,
                                (juce::Component*) &randomAll, (juce::Component*) &templates, (juce::Component*) &clearSteps, (juce::Component*) &clearAll, (juce::Component*) &addLane, (juce::Component*) &swing, (juce::Component*) &master,
                                (juce::Component*) &follow, (juce::Component*) &bpm, (juce::Component*) &status, (juce::Component*) &patternLabel, (juce::Component*) &barsLabel,
                                (juce::Component*) &midiChip, (juce::Component*) &wavChip, (juce::Component*) &stemsChip }) addAndMakeVisible (c);
    addAndMakeVisible (byMidi);
    byMidi.setTooltip ("For all four: drums, fill, cymbals and risers. Put a MIDI item on the track of this plug-in: they sound only while there is a note, any note. They begin with it, from the first step on the left, and stop where it ends. The fill and the risers end exactly where the note ends (in REAPER, where that is known beforehand; elsewhere \"every\" counts from the start of the note).");
    byMidi.onClick = [this]
    {
        const bool b = byMidi.getToggleState();
        proc.edit ([b] (Project& q) { q.byMidi = b; });
        message (b ? "Everything now plays only where there is a MIDI note on this track, from the first step, as long as it lasts" : "Everything plays along with the DAW again");
    };
    addChildComponent (existing);
    addChildComponent (midiToTracks);
    midiToTracks.setTooltip ("Reads the MIDI items on the track of this plug-in and puts your samples at the places of the notes: a track per sound, an item per hit. The MIDI items stay there, muted. With \"On existing tracks\": on tracks named like the sounds (Kick, Snare...), new ones for the rest. Ctrl+Z in REAPER takes it back.");
    midiToTracks.onClick = [this] { layOutMidi(); };
    existing.setVisible (proc.reaper.available());
    existing.setToggleState (proc.library.usesExistingTracks(), juce::dontSendNotification);
    existing.setTooltip ("For \"WAV x lanes\" and \"Fill x layers\".  Off: a new track per sound.  On: drop it on a track of REAPER, and the sounds go on the tracks from there down, one each. If that track is named like one of the sounds (Kick, Snare...), each goes to the track with its name. Sounds without a track get a new one. Faders stay as they are.");
    existing.onClick = [this] { proc.library.setExistingTracks (existing.getToggleState()); showTab (tab()); };

    browser.folder.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose the folder with your Splice samples", proc.library.getFolder());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
        { if (fc.getResult().isDirectory()) proc.library.setFolder (fc.getResult()); });
    };
    addChildComponent (presets);
    addChildComponent (patternPresets);
    addChildComponent (fillPresets);
    soundsTab.onClick = [this] { showPage (Page::sounds); };
    presetsTab.onClick = [this] { showPage (Page::soundPresets); };
    patternsTab.onClick = [this] { showPage (Page::patternPresets); };
    presetsTab.setTooltip ("Save and load all sounds together");
    patternsTab.setTooltip ("Save and load the steps of a pattern");
    showPage (Page::sounds);
    for (auto* b : { &drumsTab, &fillTab, &cymbalsTab, &risersTab }) addAndMakeVisible (*b);
    for (int i = 0; i < numPages; ++i)
    {
        addAndMakeVisible (soundButtons[(size_t) i]);
        soundButtons[(size_t) i].setTitle (juce::String (pageNames[i]) + ": sound on or off");
        soundButtons[(size_t) i].pressed = [this, i] (bool only)
        {
            if (only) proc.soundsOnly (i); else proc.setSounds (i, ! proc.project().sounds[(size_t) i]);
            juce::StringArray on;
            for (int k = 0; k < numPages; ++k) if (proc.project().sounds[(size_t) k]) on.add (pageNames[k]);
            message (on.isEmpty() ? juce::String ("All four are silent") : "You hear: " + on.joinIntoString (", "));
        };
    }
    addChildComponent (fill);
    addChildComponent (cymbals);
    addChildComponent (risers);
    cymbalsTab.onClick = [this] { showTab (2); };
    risersTab.onClick = [this] { showTab (3); };
    cymbalsTab.setTooltip ("Crashes, rides, impacts: on the first beat of every few bars, or right after the fill");
    risersTab.setTooltip ("Sounds that rise: they start earlier and end on the bar line");
    drumsTab.onClick = [this] { showFill (false); };
    fillTab.onClick = [this] { showFill (true); };
    drumsTab.setToggleState (true, juce::dontSendNotification);
    fillTab.setTooltip ("Layers of samples that lead into the next bar, whole or cut up");
    browser.search.onKey = [this] (const juce::KeyPress& k) { return keyPressed (k); };

    play.onClick = [this]
    {
        if (proc.hostIsPlaying()) { message ("The DAW is playing: stop it there"); return; }
        if (proc.isFreeRunning()) proc.stopAll(); else proc.setFreeRun (true, tab());
        if (proc.isFreeRunning() && ! nothingHeard().isEmpty()) message (nothingHeard());
    };
    play.setTooltip ("Plays without starting the DAW. What is heard is up to the speakers beside the tabs. One of them alone (other than the drums) goes round and round.");
    undo.onClick = [this] { proc.undo(); };
    redo.onClick = [this] { proc.redo(); };
    undo.setTooltip ("Ctrl+Z"); redo.setTooltip ("Ctrl+Y");
    randomAll.setColour (juce::TextButton::buttonColourId, C::accent.darker (0.45f));
    randomAll.setTooltip ("New sounds for all lanes that are not locked, on the other pages for all layers. The pattern stays.");
    randomAll.onClick = [this] { randomSounds(); };
    templates.onClick = [this] { templatesMenu(); };
    clearSteps.onClick = [this] { clearPage (false); };
    clearAll.onClick = [this] { clearPage (true); };
    addLane.onClick = [this]
    {
        if (proc.project().lanes.size() >= (size_t) maxLanes) return;
        proc.edit ([] (Project& q) { q.lanes.push_back ({}); });
        selectLane ((int) proc.project().lanes.size() - 1);
    };
    patternLabel.setText ("Pattern", juce::dontSendNotification);
    barsLabel.setText ("Bars", juce::dontSendNotification);
    for (auto* l : { &patternLabel, &barsLabel }) { l->setFont (font (12.5f)); l->setJustificationType (juce::Justification::centredRight); }
    for (int i = 0; i < numPatterns; ++i)
    {
        auto* b = patternButtons.add (new juce::TextButton (juce::String::charToString ((juce::juce_wchar) ('A' + i))));
        addAndMakeVisible (b);
        b->setTooltip ("Shift + click: copy the current pattern here");
        b->onClick = [this, i]
        {
            const bool copy = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
            proc.edit ([&] (Project& q) { if (copy) q.patterns[(size_t) i] = q.pattern(); q.current = i; });
        };
    }
    for (int bars : { 1, 2, 4 })
    {
        auto* b = barButtons.add (new juce::TextButton (juce::String (bars)));
        addAndMakeVisible (b);
        b->onClick = [this, bars]
        {
            proc.edit ([&] (Project& q)
            {
                auto& pat = q.pattern();
                for (auto& l : pat.steps)                       // growing an unused second half repeats what is there
                    for (int from = pat.numSteps(); from < bars * 16; from *= 2)
                        if (std::none_of (l.begin() + from, l.begin() + juce::jmin (maxSteps, from * 2), [] (const Step& s) { return s.vel > 0; }))
                            std::copy (l.begin(), l.begin() + from, l.begin() + from);
                pat.bars = bars;
            });
        };
    }
    auto top = [this] (Knob& k, const char* name, double min, double max, double step, float Project::* field)
    {
        k.label.setText (name, juce::dontSendNotification);
        k.label.setFont (font (12.0f));
        k.slider.setRange (min, max, step);
        k.slider.setDoubleClickReturnValue (true, 0.0);
        k.slider.onDragStart = k.slider.onDragEnd = [this] { proc.endGroup(); };
        k.slider.onValueChange = [this, &k, field, name] { if (! updating) proc.edit ([&] (Project& q) { q.*field = (float) k.slider.getValue(); }, name); };
    };
    addChildComponent (fade);
    fade.label.setText ("Fade", juce::dontSendNotification);
    fade.label.setFont (font (12.0f));
    fade.slider.setRange (0, 1, 0.01);
    fade.slider.setDoubleClickReturnValue (true, 0.0);
    fade.slider.onDragStart = fade.slider.onDragEnd = [this] { proc.endGroup(); };
    fade.slider.onValueChange = [this] { if (! updating) proc.edit ([&] (Project& q) { q.fill().fade = (float) fade.slider.getValue(); }, "Fade"); };
    fade.slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100)) + " %"; };
    fade.slider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0; };
    fade.slider.setTooltip ("Every cut of this fill fades out: the further up, the earlier it begins. At 100 % right from the start of the cut.");
    top (swing, "Swing", 0, 1, 0.01, &Project::swing);
    top (master, "Volume", -40, 12, 0.1, &Project::master);
    swing.slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100)) + " %"; };
    swing.slider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0; };
    swing.slider.setTooltip ("For the drums and the fills: every second 16th comes later, at 100 % as in triplets. In a fill with steps of 1/8: every second 8th. The parts of a phrase in a fill too; loops on the Drums page keep their own feel.");
    master.slider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
    follow.setTooltip ("On: the pattern plays whenever the DAW plays. Turn it off when the track has the exported MIDI, or you hear everything twice.");
    follow.onClick = [this] { const bool on = follow.getToggleState(); proc.edit ([on] (Project& q) { q.followHost = on; }); };
    bpm.setFont (font (17.0f, true));
    bpm.setColour (juce::Label::textColourId, C::text);
    bpm.setTooltip ("Tempo of the DAW. In the stand-alone app, double-click to type one.");
    bpm.setEditable (false, juce::JUCEApplicationBase::isStandaloneApp());
    bpm.onTextChange = [this] { proc.setTempo (bpm.getText().getDoubleValue()); };
    status.setFont (font (12.5f));

    auto failed = [this] (const juce::String& s) { message (s, true); };
    auto unlink = [this] (const juce::String& what)
    {
        if (proc.project().followHost) proc.edit ([] (Project& q) { q.followHost = false; });
        message (what + " exported. \"Play with DAW\" is now off, so nothing sounds twice.");
    };
    stemsChip.placesItself = [this]
    {
        if (! proc.reaper.available()) return false;
        message (! existing.getToggleState() ? (tab() == 3 ? "Drop it where the risers should end: a new track per sound" : "Drop it on the timeline: a new track per sound, an item per hit")
                                             : "Drop it on the first track to use: one sound per track from there down.  On a track named like a sound (Kick, Snare...): by name");
        return true;
    };
    stemsChip.place = [this]
    {
        using Result = ReaperHost::Result;
        const int page = tab();
        const auto tracks = proc.exportItems (page);
        if (tracks.empty()) { message ("Nothing to export: this pattern makes no sound yet", true); return; }
        const auto result = proc.reaper.dropAtMouse (tracks, ! existing.getToggleState(), page == 1 ? "Splice Drum Pad: fill as items" : page == 2 ? "Splice Drum Pad: cymbals as items" : page == 3 ? "Splice Drum Pad: risers as items" : "Splice Drum Pad: pattern as items", stemsChip.dropped);
        if (result != Result::done) message (result == Result::notOnTimeline ? "Drop it on the timeline of REAPER" : result == Result::notOnTrack ? "There is no track here: drop it on a track, or switch off \"On existing tracks\"" : "REAPER did not take the items", true);
    };
    auto files = [] (const juce::File& f) { return f == juce::File() ? juce::StringArray() : juce::StringArray (f.getFullPathName()); };
    auto pageOff = [this]                                       // of the page the file came from
    {
        const int t = tab(), before = t == 3 && ! proc.reaper.available() ? barsBefore (*proc.getSnapshot(), proc.currentBpm(), 1) : 0;
        proc.setSounds (t, false);
        message (juce::String ("Exported. ") + pageNames[t] + (t == 1 ? " is" : " are") + " now switched off (the speaker beside the tab), so nothing sounds twice." + (before > 0 ? " The file starts " + juce::String (before) + (before == 1 ? " bar" : " bars") + " before the bar line." : ""));
    };
    midiChip.make = [this, files] { return files (proc.exportMidi()); };
    midiChip.text = "MIDI"; midiChip.sub = "drag to this track";
    midiChip.setTooltip ("Drop it on the track with this plug-in: the item then plays the sounds. Files are kept in Documents/Splice Drum Pad.");
    midiChip.dropped = [unlink] { unlink ("MIDI"); };
    wavChip.make = [this, files] { return files (tab() >= 2 ? proc.exportCorner (tab() - 2) : inFill() ? proc.exportFill() : proc.exportWav()); };
    wavChip.dropped = [this, unlink, pageOff] { if (tab() > 0) pageOff(); else unlink ("WAV"); };
    stemsChip.make = [this] { return tab() >= 2 ? proc.exportRows (tab() - 2) : inFill() ? proc.exportLayers() : proc.exportStems(); };
    stemsChip.dropped = [this, unlink, pageOff] { if (tab() > 0) pageOff(); else unlink ("WAV files"); };
    for (auto* c : { &midiChip, &wavChip, &stemsChip }) { c->failed = failed; c->setRepaintsOnMouseActivity (true); c->setMouseCursor (juce::MouseCursor::DraggingHandCursor); }

    addAndMakeVisible (updateButton);
    addAndMakeVisible (updateLabel);
    updateLabel.setFont (font (12.0f));
    updateLabel.setJustificationType (juce::Justification::centredRight);
    updateButton.setTooltip ("New versions are exchanged while the DAW stays open");
    updateButton.onClick = [this]
    {
        if (updater->getState() == UpdateChecker::State::updateAvailable) updater->downloadAndInstall(); else updater->checkNow();
    };
    updater->broadcaster.addChangeListener (this);
    if (updater->getState() == UpdateChecker::State::idle) updater->checkNow();
    refreshUpdate();

    proc.addChangeListener (this);
    proc.library.addChangeListener (this);
    proc.library.scanOnce();
    browser.kind = (int) laneCopy().kind;
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (1040, 620, 2200, 1500);
    setSize (1220, 720);
    showTab (last.tab);
    refresh();
    browser.refresh();
    if (proc.library.getFolder() == juce::File()) message ("Choose the folder with your Splice samples (top left)");
    startTimerHz (30);
}

SpliceDrumPadEditor::~SpliceDrumPadEditor()
{
    updater->broadcaster.removeChangeListener (this);
    proc.removeChangeListener (this);
    proc.library.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void SpliceDrumPadEditor::changeListenerCallback (juce::ChangeBroadcaster* b)
{
    if (b == &updater->broadcaster) refreshUpdate();
    else if (b == &proc.library) { browser.refresh(); grid.repaint(); fill.repaint(); cymbals.repaint(); risers.repaint(); }
    else refresh();
}

void SpliceDrumPadEditor::refreshUpdate()
{
    using S = UpdateChecker::State;
    const auto st = updater->getState();
    const bool available = st == S::updateAvailable;
    updateLabel.setText (st == S::disabled ? juce::String() : updater->getStatusText(), juce::dontSendNotification);
    updateButton.setButtonText (available ? "Update now" : "Check updates");
    updateButton.setColour (juce::TextButton::buttonColourId, available ? C::accent.darker (0.3f) : C::panelHi);
    updateButton.setEnabled (st != S::checking && st != S::downloading);
    updateButton.setVisible (st != S::disabled);
}

void SpliceDrumPadEditor::refresh()
{
    const juce::ScopedValueSetter<bool> sv (updating, true);
    const auto& p = proc.project();
    selected = inRange (selected);
    juce::TextButton* tabs[] = { &drumsTab, &fillTab, &cymbalsTab, &risersTab };
    for (int i = 0; i < numPages; ++i)
    {
        const bool heard = p.sounds[(size_t) i];
        auto& b = soundButtons[(size_t) i];
        b.setToggleState (heard, juce::dontSendNotification);
        b.setTooltip (juce::String (pageNames[i]) + (heard ? ": on. Click: silent." : ": silent. Click: on.") + "  Right-click or Ctrl + click: only this one, once more: all of them");
        b.repaint();
        tabs[i]->setColour (juce::TextButton::textColourOffId, heard ? C::text : C::dim.withAlpha (0.7f));
    }
    for (int i = 0; i < patternButtons.size(); ++i)
    {
        patternButtons[i]->setToggleState (i == p.current, juce::dontSendNotification);
        bool used = false;
        for (auto& l : p.patterns[(size_t) i].steps) for (auto& s : l) used = used || s.vel > 0;
        patternButtons[i]->setColour (juce::TextButton::textColourOffId, used ? C::text : C::dim.withAlpha (0.7f));
    }
    for (int i = 0; i < 3; ++i) barButtons[i]->setToggleState (p.pattern().bars == 1 << i, juce::dontSendNotification);
    swing.slider.setValue (p.swing, juce::dontSendNotification);
    master.slider.setValue (p.master, juce::dontSendNotification);
    fade.slider.setValue (p.fill().fade, juce::dontSendNotification);
    fade.slider.updateText(); swing.slider.updateText(); master.slider.updateText();
    follow.setToggleState (p.followHost, juce::dontSendNotification);
    follow.setEnabled (! p.byMidi);
    byMidi.setToggleState (p.byMidi, juce::dontSendNotification);
    undo.setEnabled (proc.canUndo());
    redo.setEnabled (proc.canRedo());
    addLane.setEnabled (p.lanes.size() < (size_t) maxLanes);
    detail.refresh();
    grid.repaint();
    fill.refresh();
    cymbals.refresh();
    risers.refresh();
}

int SpliceDrumPadEditor::inRange (int slot) const
{
    const auto& p = proc.project();
    if (isCorner (slot)) return cornerSlot (cornerOf (slot), juce::jmin (rowOf (slot), p.corners[(size_t) cornerOf (slot)].numRows() - 1));
    if (isLayer (slot)) return juce::jmin (slot, firstLayer + p.fill().numLayers() - 1);
    return juce::jlimit (0, juce::jmax (0, (int) p.lanes.size() - 1), slot);
}

void SpliceDrumPadEditor::clearPage (bool all)
{
    if (all && proc.playingOnly() > 0) proc.stopAll();
    if (inFill()) { fill.current = -1; fill.clearPicked(); }
    if (! proc.clear (tab(), all)) { message ("There is nothing to clear"); return; }
    refresh();
    selectLane (all && tab() > 0 ? (inFill() ? firstLayer : cornerSlot (tab() - 2, 0)) : selected, false);
    browser.refresh();
    message (all ? "Cleared. Undo brings it back." : "The steps are cleared, the sounds stay. Undo brings them back.");
}

void SpliceDrumPadEditor::showPage (Page page)
{
    if (tab() >= 2 || (inFill() && page == Page::soundPresets)) page = Page::sounds;      // the others are for the drums
    if (tab() < 2) (inFill() ? proc.view.fillPage : proc.view.page) = (int) page;
    soundsTab.setToggleState (page == Page::sounds, juce::dontSendNotification);
    presetsTab.setToggleState (page == Page::soundPresets, juce::dontSendNotification);
    patternsTab.setToggleState (page == Page::patternPresets, juce::dontSendNotification);
    auto* before = visiblePresets();
    auto* next = page == Page::soundPresets ? &presets : page != Page::patternPresets ? nullptr : inFill() ? &fillPresets : &patternPresets;
    if (next != nullptr && next != before) next->refresh();     // another window may have saved some
    if (next == nullptr && before != nullptr) { browser.kind = (int) laneCopy().kind; browser.refresh(); }     // a preset may have changed the lane
    browser.setVisible (next == nullptr);
    presets.setVisible (next == &presets);
    patternPresets.setVisible (next == &patternPresets);
    fillPresets.setVisible (next == &fillPresets);
}

void SpliceDrumPadEditor::SoundButton::paintButton (juce::Graphics& g, bool over, bool)
{
    const bool on = getToggleState();
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour ((on ? C::accent.darker (0.45f) : C::panelHi).brighter (over ? 0.15f : 0.0f));
    g.fillRoundedRectangle (r, 5.0f);
    const auto c = r.getCentre().translated (-3.5f, 0.0f);
    juce::Path p;
    p.addRectangle (c.x - 4.5f, c.y - 2.0f, 3.0f, 4.0f);
    p.addQuadrilateral (c.x - 1.5f, c.y - 2.0f, c.x + 2.0f, c.y - 5.0f, c.x + 2.0f, c.y + 5.0f, c.x - 1.5f, c.y + 2.0f);
    g.setColour (on ? C::text : C::dim);
    g.fillPath (p);
    juce::Path w;
    if (on)
    {
        w.addCentredArc (c.x + 2.5f, c.y, 3.0f, 3.0f, 0.0f, 0.6f, 2.54f, true);
        w.addCentredArc (c.x + 2.5f, c.y, 6.0f, 6.0f, 0.0f, 0.6f, 2.54f, true);
    }
    else
    {
        g.setColour (C::error);
        w.startNewSubPath (c.x + 4.5f, c.y - 2.5f); w.lineTo (c.x + 9.5f, c.y + 2.5f);
        w.startNewSubPath (c.x + 9.5f, c.y - 2.5f); w.lineTo (c.x + 4.5f, c.y + 2.5f);
    }
    g.strokePath (w, juce::PathStrokeType (1.5f));
}

// Why Play stays silent, if it does because of the speakers
juce::String SpliceDrumPadEditor::nothingHeard() const
{
    const auto& p = proc.project();
    for (int i = 0; i < numPages; ++i) if (p.plays (i)) return {};
    for (auto on : p.sounds) if (! on) return "Nothing to hear: see which speakers beside the tabs are off";
    return {};
}

void SpliceDrumPadEditor::showTab (int t)
{
    const bool on = t > 0;
    fill.setVisible (t == 1);
    cymbals.setVisible (t == 2);
    risers.setVisible (t == 3);
    grid.setVisible (! on);
    proc.view.tab = t;
    // The pages share nothing but tempo, volume and undo: on the others than the drums only what belongs to them is there
    patternsTab.setButtonText (on ? "Fill presets" : "Pattern presets");
    patternsTab.setTooltip (on ? "Save and load fills" : "Save and load the steps of a pattern");
    patternsTab.setVisible (t < 2);
    browser.dry.setVisible (t != 3);
    browser.risers.setVisible (t == 3);
    showPage ((Page) (on ? proc.view.fillPage : proc.view.page));
    int n = 0;
    for (auto* b : { &drumsTab, &fillTab, &cymbalsTab, &risersTab }) b->setToggleState (n++ == t, juce::dontSendNotification);
    for (juce::Component* c : { (juce::Component*) &templates, (juce::Component*) &addLane, (juce::Component*) &barsLabel,
                                (juce::Component*) &patternLabel, (juce::Component*) &follow, (juce::Component*) &midiChip, (juce::Component*) &presetsTab }) c->setVisible (! on);
    swing.setVisible (t < 2);
    fade.setVisible (t == 1);
    for (auto* all : { &patternButtons, &barButtons }) for (auto* b : *all) b->setVisible (! on);
    static const char* names[] = { "WAV", "Fill", "Cymbals", "Risers" }, * subs[] = { "all in one file", "WAV of the fill", "WAV, all in one", "WAV, all in one" };
    wavChip.text = names[t]; wavChip.sub = subs[t];
    stemsChip.text = t == 0 ? "WAV x lanes" : juce::String (t == 1 ? "Fill" : names[t]) + " x layers";
    stemsChip.sub = proc.reaper.available() ? (existing.getToggleState() ? "to existing tracks" : "to new tracks") : on ? "one file per layer" : "one file per lane";
    midiToTracks.setVisible (! on && proc.reaper.available());
    for (auto* c : { &midiChip, &wavChip, &stemsChip }) c->repaint();
    static const char* what[] = { "this pattern", "this fill", "the cymbals", "the risers" };
    clearSteps.setTooltip (juce::String ("Clears the steps of ") + what[t] + ". The sounds stay. The same button on every page.");
    clearAll.setTooltip (juce::String ("Clears the steps of ") + what[t] + (t == 0 ? ", and takes the sounds out of all lanes that are not locked." : ", and takes all its layers and sounds out.") + " The other pages stay. Undo brings it back.");
    resized();
    selectLane (inRange (proc.view.slot[(size_t) t]));
    browser.refresh();
}

void SpliceDrumPadEditor::selectLane (int lane, bool showKind)
{
    const bool changed = lane != selected;
    selected = lane;
    proc.view.slot[(size_t) (isCorner (lane) ? 2 + cornerOf (lane) : isLayer (lane) ? 1 : 0)] = lane;
    if (changed && showKind && browser.search.isEmpty()) browser.kind = (int) laneCopy().kind;
    if (changed) browser.refresh();
    detail.refresh();
    grid.repaint();
    fill.repaint();
    cymbals.repaint();
    risers.repaint();
}

void SpliceDrumPadEditor::useSample (const SampleInfo& s, int lane)
{
    if (proc.project().at (lane).lock)
    {
        proc.previewFile (s.file);
        message ("This lane is locked: only playing it");
        return;
    }
    if (proc.project().at (lane).path != s.file.getFullPathName()) proc.setLaneSample (lane, s);
    if (! isPlaying()) proc.previewLane (lane);        // while the pattern plays you hear it in there
    browser.refresh();
}

void SpliceDrumPadEditor::message (const juce::String& s, bool problem)
{
    status.setColour (juce::Label::textColourId, problem ? C::error : C::warm);
    status.setText (s, juce::dontSendNotification);
    messageTime = juce::Time::getMillisecondCounter();
}

void SpliceDrumPadEditor::layOutMidi()
{
    const auto midi = proc.reaper.readTrack();
    if (midi.track == nullptr) { message ("REAPER does not say which track this is", true); return; }
    if (midi.notes.empty()) { message ("There is no MIDI on the track of this plug-in (muted items do not count)", true); return; }
    const auto tracks = proc.exportItems (midi.notes);
    if (tracks.empty()) { message ("These notes play none of the sounds here: the first lane is C2 (36), the next one C#2, loops from C4 (60)", true); return; }
    const auto& p = proc.project();
    // with "Only on MIDI" the notes are also needed by the others: then the drums are switched off instead
    const bool needed = p.byMidi && (p.plays (1) || p.plays (2) || p.plays (3));
    const auto result = proc.reaper.placeOnTracks (tracks, midi, ! existing.getToggleState(), ! needed, "Splice Drum Pad: MIDI as items", [this, needed]
    {
        if (needed || proc.project().followHost) proc.edit ([needed] (Project& q) { q.followHost = false; if (needed) q.sounds[0] = false; });
    });
    if (result != ReaperHost::Result::done) { message ("REAPER did not take the items", true); return; }
    int n = 0;
    for (auto& t : tracks) n += (int) t.items.size();
    message (juce::String (n) + (n == 1 ? " hit on " : " hits on ") + juce::String (tracks.size()) + (tracks.size() == 1 ? " track. " : " tracks. ")
             + (needed ? "The drums are switched off here (the speaker), so nothing sounds twice." : "The MIDI is muted, so nothing sounds twice."));
}

void SpliceDrumPadEditor::randomSounds()
{
    if (inFill()) fill.clearPicked();
    const int n = proc.randomise (-1 - tab(), browser.favourites.getToggleState(), browser.dry.getToggleState());
    if (n == 0) message (tab() > 0 ? ((inFill() ? proc.project().fill().empty() : proc.project().corners[(size_t) tab() - 2].empty()) ? "Pick a sound for a layer first" : "No other sounds of these kinds to pick from") : "Nothing to pick from. Check the folder, the filters and the locks.", true);
    browser.refresh();
}

void SpliceDrumPadEditor::templatesMenu()
{
    // one bar or two per kind: X = accent, x = normal, o = ghost
    struct T { const char* name; float swing; std::vector<std::pair<Kind, const char*>> rows; };
    static const std::vector<T> list {
        { "Pop chorus (kick 1, 3&, 4&)", 0, { { Kind::kick, "X.........x...x...x.....x......." }, { Kind::snare, "....X.......X..." }, { Kind::hat, "x.x.x.x.x.x.x.x." } } },
        { "Drum & bass", 0, { { Kind::kick, "X.........x....." }, { Kind::snare, "....X.......X..." }, { Kind::hat, "x.x.x.x.x.x.x.x." } } },
        { "Break", 0, { { Kind::kick, "X.x.......xx....X.x.......x....." }, { Kind::snare, "....X..o.o..X..o....X..o.o....X." }, { Kind::hat, "x.x.x.x.x.x.x.x." } } },
        { "Four on the floor", 0, { { Kind::kick, "X...X...X...X..." }, { Kind::clap, "....X.......X..." }, { Kind::openHat, "..x...x...x...x." }, { Kind::hat, "x.o.x.o.x.o.x.o." } } },
        { "2-step", 0.5f, { { Kind::kick, "X.........x....." }, { Kind::snare, "....X.......X..." }, { Kind::hat, "..x..xx...x..xx." } } },
        { "Half-time", 0, { { Kind::kick, "X......x..x....." }, { Kind::snare, "........X......." }, { Kind::hat, "x.x.x.x.x.x.xxxx" } } },
    };
    juce::PopupMenu m;
    m.addSectionHeader ("Replaces the drum steps of this pattern");
    for (int i = 0; i < (int) list.size(); ++i) m.addItem (i + 1, list[(size_t) i].name);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (templates), [this] (int r)
    {
        if (r == 0) return;
        const auto& t = list[(size_t) r - 1];
        proc.edit ([&] (Project& p)
        {
            auto& pat = p.pattern();
            p.swing = t.swing;
            for (size_t i = 0; i < p.lanes.size(); ++i) if (! p.lanes[i].loop) pat.steps[i].fill ({});
            for (auto& row : t.rows)
            {
                size_t lane = 0;
                while (lane < p.lanes.size() && (p.lanes[lane].kind != row.first || p.lanes[lane].loop)) ++lane;
                if (lane == p.lanes.size())
                {
                    if (lane >= (size_t) maxLanes) continue;
                    p.lanes.push_back ({});
                    p.lanes.back().kind = row.first;
                }
                const juce::String s (row.second);
                for (int i = 0; i < maxSteps; ++i)
                {
                    const auto c = s[i % s.length()];
                    pat.steps[lane][(size_t) i] = { (juce::uint8) (c == 'X' ? 120 : c == 'x' ? 100 : c == 'o' ? 45 : 0), 1 };
                }
            }
        });
    });
}

void SpliceDrumPadEditor::timerCallback()
{
    const int step = proc.playingStep();
    bool lit = step != lastStep;
    lastStep = step;
    for (size_t i = 0; i < (size_t) maxLanes; ++i)
    {
        const int n = proc.engine.hitCounter[i].load (std::memory_order_relaxed);
        if (n != grid.seen[i]) { grid.seen[i] = n; grid.light[i] = 1.0f; lit = true; }
        else if (grid.light[i] > 0.0f) { grid.light[i] = grid.light[i] < 0.05f ? 0.0f : grid.light[i] * 0.8f; lit = true; }
    }
    for (int i = 0; i < maxLayers; ++i)
    {
        const auto k = (size_t) i;
        const int n = proc.engine.hitCounter[(size_t) (firstLayer + i)].load (std::memory_order_relaxed);
        if (n != fill.seen[k]) { fill.seen[k] = n; fill.light[k] = 1.0f; lit = true; }
        else if (fill.light[k] > 0.0f) { fill.light[k] = fill.light[k] < 0.05f ? 0.0f : fill.light[k] * 0.8f; lit = true; }
    }
    for (auto* v : { &cymbals, &risers })
    {
        for (int i = 0; i < maxRows; ++i)
        {
            const auto k = (size_t) i;
            const int n = proc.engine.hitCounter[(size_t) v->slot (i)].load (std::memory_order_relaxed);
            if (n != v->seen[k]) { v->seen[k] = n; v->light[k] = 1.0f; lit = true; }
            else if (v->light[k] > 0.0f) { v->light[k] = v->light[k] < 0.05f ? 0.0f : v->light[k] * 0.8f; lit = true; }
        }
        if (const int c = proc.playingCorner (v->corner); c != lastCorner[(size_t) v->corner]) { lastCorner[(size_t) v->corner] = c; lit = true; }
    }
    if (const int c = proc.playingCell(); c != lastCell) { lastCell = c; lit = true; }
    if (lit) (tab() == 2 ? (juce::Component&) cymbals : tab() == 3 ? (juce::Component&) risers : inFill() ? (juce::Component&) fill : (juce::Component&) grid).repaint();
    const bool on = proc.isFreeRunning();
    play.setButtonText (on ? "Stop" : "Play");
    play.setToggleState (on, juce::dontSendNotification);
    if (! bpm.isBeingEdited()) bpm.setText (juce::String (proc.currentBpm(), std::abs (proc.currentBpm() - std::round (proc.currentBpm())) < 0.005 ? 0 : 2) + " BPM", juce::dontSendNotification);
    if (messageTime != 0 && juce::Time::getMillisecondCounter() - messageTime > 7000) { status.setText ({}, juce::dontSendNotification); messageTime = 0; }
}

bool SpliceDrumPadEditor::keyPressed (const juce::KeyPress& k)
{
    const auto cmd = juce::ModifierKeys::commandModifier;
    if (k == juce::KeyPress::downKey) { if (auto* l = visiblePresets()) l->step (1); else browser.step (1); return true; }
    if (k == juce::KeyPress::upKey) { if (auto* l = visiblePresets()) l->step (-1); else browser.step (-1); return true; }
    if (inFill() && (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)) { fill.silence(); return true; }
    if (k == juce::KeyPress ('z', cmd, 0)) { proc.undo(); return true; }
    if (k == juce::KeyPress ('y', cmd, 0) || k == juce::KeyPress ('z', cmd | juce::ModifierKeys::shiftModifier, 0)) { proc.redo(); return true; }
    return false;
}

void SpliceDrumPadEditor::paint (juce::Graphics& g)
{
    g.fillAll (C::bg);
    g.setColour (C::text);
    g.setFont (font (18.0f, true));
    g.drawText ("Splice Drum Pad", 14, 8, 170, 24, juce::Justification::centredLeft);
    g.setColour (C::dim);
    g.setFont (font (11.0f));
    g.drawText ("v" JucePlugin_VersionString, 14, 31, 100, 14, juce::Justification::centredLeft);
}

void SpliceDrumPadEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (80);
    auto line1 = top.removeFromTop (30);
    top.removeFromTop (12);
    auto line2 = top.removeFromTop (26);
    auto knobs = juce::Rectangle<int> (line1.getRight() - 132, 4, 132, 84);
    swing.setBounds (knobs.removeFromLeft (66));
    master.setBounds (knobs);
    fade.setBounds (swing.getBounds().translated (-66, 0));
    line1.removeFromRight (inFill() ? 206 : 140); line2.removeFromRight (inFill() ? 206 : 140);

    line1.removeFromLeft (176);
    play.setBounds (line1.removeFromLeft (70)); line1.removeFromLeft (8);
    bpm.setBounds (line1.removeFromLeft (104)); line1.removeFromLeft (4);
    auto checks = line1.removeFromLeft (128).withY (4).withHeight (44);
    follow.setBounds (checks.removeFromTop (22));
    byMidi.setBounds (checks);
    stemsChip.setBounds (line1.removeFromRight (138).withHeight (34)); line1.removeFromRight (6);
    wavChip.setBounds (line1.removeFromRight (112).withHeight (34)); line1.removeFromRight (6);
    midiChip.setBounds (line1.removeFromRight (130).withHeight (34));

    undo.setBounds (line2.removeFromLeft (56)); line2.removeFromLeft (4);
    redo.setBounds (line2.removeFromLeft (56)); line2.removeFromLeft (12);
    randomAll.setBounds (line2.removeFromLeft (118)); line2.removeFromLeft (8);
    patternLabel.setBounds (line2.removeFromLeft (56)); line2.removeFromLeft (2);
    for (auto* b : patternButtons) { b->setBounds (line2.removeFromLeft (26)); line2.removeFromLeft (3); }
    barsLabel.setBounds (line2.removeFromLeft (40)); line2.removeFromLeft (2);
    for (auto* b : barButtons) { b->setBounds (line2.removeFromLeft (26)); line2.removeFromLeft (3); }
    line2.removeFromLeft (8);
    templates.setBounds (line2.removeFromLeft (88));
    midiToTracks.setBounds (line2.removeFromRight (106)); line2.removeFromRight (6);
    const bool roomBelowChip = line2.getWidth() >= 150;          // else in the row of the tabs

    auto bottom = r.removeFromBottom (22);
    addLane.setBounds (bottom.removeFromRight (100));
    bottom.removeFromRight (8);
    updateButton.setBounds (bottom.removeFromRight (104));
    bottom.removeFromRight (4);
    updateLabel.setBounds (bottom.removeFromRight (juce::jmin (340, bottom.getWidth() / 2)));
    status.setBounds (bottom);
    r.removeFromBottom (6);
    auto left = r.removeFromLeft (318);
    auto tabs = left.removeFromTop (26);
    soundsTab.setBounds (tabs.removeFromLeft (76)); tabs.removeFromLeft (4);
    if (tab() >= 2) soundsTab.setBounds (left.getX(), tabs.getY(), left.getWidth(), 26);
    if (tab() == 0) { presetsTab.setBounds (tabs.removeFromLeft (115)); tabs.removeFromLeft (4); }
    patternsTab.setBounds (tabs);
    left.removeFromTop (5);
    browser.setBounds (left);
    presets.setBounds (left);
    patternPresets.setBounds (left);
    fillPresets.setBounds (left);
    r.removeFromLeft (8);
    auto views = r.removeFromTop (26);
    {
        juce::TextButton* all[] = { &drumsTab, &fillTab, &cymbalsTab, &risersTab };
        const int widths[] = { 56, 42, 68, 56 };
        for (int i = 0; i < numPages; ++i)
        {
            soundButtons[(size_t) i].setBounds (views.removeFromLeft (26)); views.removeFromLeft (1);
            all[i]->setBounds (views.removeFromLeft (widths[i])); views.removeFromLeft (8);
        }
    }
    clearAll.setBounds (views.removeFromRight (74)); views.removeFromRight (4);
    clearSteps.setBounds (views.removeFromRight (90)); views.removeFromRight (8);
    existing.setBounds (roomBelowChip ? line2.removeFromRight (146) : views.removeFromRight (146));
    r.removeFromTop (5);
    detail.setBounds (r.removeFromBottom (128));
    r.removeFromBottom (8);
    grid.setBounds (r);
    fill.setBounds (r);
    cymbals.setBounds (r);
    risers.setBounds (r);
}
