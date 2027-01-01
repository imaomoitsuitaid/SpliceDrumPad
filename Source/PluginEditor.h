#pragma once
#include "PluginProcessor.h"
#include "UpdateChecker.h"

class SpliceDrumPadEditor : public juce::AudioProcessorEditor,
                            public juce::DragAndDropContainer,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit SpliceDrumPadEditor (SpliceDrumPadProcessor&);
    ~SpliceDrumPadEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // ---- pieces (public for the snapshot tool) ----
    struct Look : public juce::LookAndFeel_V4
    {
        Look();
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
        juce::Font getTextButtonFont (juce::TextButton&, int) override;
    };

    struct Knob : public juce::Component
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        Knob() { addAndMakeVisible (slider); addAndMakeVisible (label); label.setJustificationType (juce::Justification::centred); }
        void resized() override
        {
            auto r = getLocalBounds();
            label.setBounds (r.removeFromTop (16));
            slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, getWidth(), 17);
            slider.setBounds (r);
        }
    };

    // Search field that leaves Up / Down (and Ctrl+Z while empty) to the editor
    struct SearchBox : public juce::TextEditor
    {
        std::function<bool (const juce::KeyPress&)> onKey;
        bool keyPressed (const juce::KeyPress& k) override
        {
            if ((k == juce::KeyPress::upKey || k == juce::KeyPress::downKey || isEmpty()) && onKey && onKey (k)) return true;
            return juce::TextEditor::keyPressed (k);
        }
    };

    // The sample list
    struct Browser : public juce::Component, private juce::ListBoxModel
    {
        explicit Browser (SpliceDrumPadEditor&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void refresh();
        void showKind (int kind);                               // -1 = all
        void step (int delta);
        const SampleInfo* at (int row) const;

        SpliceDrumPadEditor& ed;
        juce::TextButton folder { "Folder..." }, rescan { "Rescan" };
        SearchBox search;
        juce::OwnedArray<juce::TextButton> kinds;               // the first one: All
        juce::ToggleButton favourites { "Favorites only" }, dry { "Dry only" }, risers { "Risers only" };     // risers: instead of dry, on that page
        juce::Label count;
        juce::ListBox list { {}, this };
        int kind = -1;
        std::vector<int> rows;

        int getNumRows() override { return (int) rows.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        void listBoxItemClicked (int, const juce::MouseEvent&) override;
        juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
        juce::String getTooltipForRow (int) override;
        void returnKeyPressed (int) override { step (0); }
    };

    // The other pages of the left side: save and load all sounds at once, or a pattern
    struct PresetList : public juce::Component, private juce::ListBoxModel
    {
        PresetList (SpliceDrumPadEditor&, Presets&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void refresh();                                         // reads the folder
        void show();                                            // applies the search
        void step (int delta);
        void load (int row);
        void save();
        void menu (int row);
        void startRename (int row);
        void endRename (bool keep);
        void select (const juce::File&);

        SpliceDrumPadEditor& ed;
        Presets& store;
        juce::TextEditor name, renamer;
        SearchBox search;
        juce::TextButton saveButton { "Save" };
        juce::Label count;
        juce::ListBox list { {}, this };
        std::vector<Preset> all, rows;
        juce::File current, renaming;                           // current: loaded or saved last

        int getNumRows() override { return (int) rows.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        void listBoxItemClicked (int, const juce::MouseEvent&) override;
        void listWasScrolled() override { endRename (true); }
        juce::String getTooltipForRow (int) override { return store.fills ? "Click: load and hear this fill.  Right-click: more" : store.patterns ? "Click: load this pattern, the sounds stay.  Right-click: more" : "Click: load these sounds, the pattern stays.  Right-click: more"; }
        void returnKeyPressed (int row) override { load (row); }
    };

    // Lanes: name, favourite, dice, lock, mute, solo, steps
    struct Grid : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
    {
        explicit Grid (SpliceDrumPadEditor& e) : ed (e) {}
        static constexpr int headWidth = 276, rulerHeight = 20;
        enum Zone { name, star, dice, lock, mute, solo, steps, none };
        struct Spot { int lane = -1; Zone zone = none; int step = -1; };
        juce::Rectangle<int> row (int lane) const;
        juce::Rectangle<int> icon (int lane, Zone) const;
        juce::Rectangle<float> cell (int lane, int step) const;
        Spot find (juce::Point<int>) const;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        juce::String getTooltip() override;
        bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("sample:"); }
        void itemDragMove (const SourceDetails& d) override { dropLane = find (d.localPosition).lane; repaint(); }
        void itemDragExit (const SourceDetails&) override { dropLane = -1; repaint(); }
        void itemDropped (const SourceDetails&) override;
        void eraseHeld();
        void laneMenu (int lane);
        void stepMenu (int lane, int step);

        SpliceDrumPadEditor& ed;
        int dropLane = -1, paintLane = -1, lastPainted = -1, velStep = -1, velStart = 0;
        bool painting = false, erasing = false, holding = false;        // holding: a step that is on, what happens to it is still open
        std::array<float, maxLanes> light {};
        std::array<int, maxLanes> seen {};
    };

    // The other page of the right side: a fill before the bar line, made of layers that can be cut up
    struct FillView : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
    {
        explicit FillView (SpliceDrumPadEditor&);
        static constexpr int headWidth = 278, headerHeight = 66, rulerHeight = 20, footerHeight = 32;
        enum Zone { name, star, dice, shuffle, reset, mute, solo, cells, none, add, addDice };
        struct Spot { int layer = -1; Zone zone = none; int cell = -1; };
        juce::Rectangle<int> row (int layer) const;
        juce::Rectangle<int> icon (int layer, Zone) const;
        juce::Rectangle<float> cell (int layer, int cell) const;    // cell: 0..31, see Fill; twice as wide for 8ths
        Spot find (juce::Point<int>) const;
        void resized() override;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        juce::String getTooltip() override;
        bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("sample:"); }
        void itemDragMove (const SourceDetails& d) override { const auto s = find (d.localPosition); dropLayer = s.zone == add || s.zone == addDice ? rows() : s.layer; repaint(); }
        void itemDragExit (const SourceDetails&) override { dropLayer = -1; repaint(); }
        void itemDropped (const SourceDetails&) override;
        void refresh();
        void cutMenu (int layer, int cell);
        void layerMenu (int layer);
        void addLayer();
        void addRandom();
        bool hasAddRow() const { return rows() < maxLayers; }       // below the last layer
        bool canReset (int layer) const;
        void silence();                                         // the selected cell
        void setPart (int part);                                // of the sample, for the selected cell
        Cut* selectedCut (Project&) const;                      // nullptr if none is selected
        int layer() const { return juce::jlimit (0, maxLayers - 1, ed.selected - firstLayer); }

        SpliceDrumPadEditor& ed;
        juce::OwnedArray<juce::TextButton> fills, every, lengths, grids;
        juce::ToggleButton stopDrums { "Drums stop during the fill" };
        juce::TextButton plain { "Uncut" }, random { "Random cuts" }, stutter { "Stutter" };
        juce::TextButton copyRow { "Copy layer" }, removeRow { "Remove" };
        int rows() const { return ed.proc.project().fill().numLayers(); }
        void chose (int layer, const juce::String& done);       // after adding, copying or removing one
        void copyLayer (int layer);
        void removeLayer (int layer);
        juce::Rectangle<int> note;
        juce::Label everyLabel, barsLabel, lengthLabel, gridLabel;
        int current = -1, dropLayer = -1, paintLayer = -1, lastPainted = -1;      // current: the selected cell
        // Several selected cells: Ctrl (or Alt) + click one by one, Shift + click all up to there, also over several layers. One bit per cell.
        using Cells = std::array<juce::uint32, maxLayers>;
        Cells picked {};
        static bool has (const Cells& p, int layer, int cell) { return (p[(size_t) layer] >> cell & 1u) != 0; }
        static void put (Cells& p, int layer, int cell, bool yes = true) { auto& m = p[(size_t) layer]; m = yes ? m | 1u << cell : m & ~(1u << cell); }
        bool several() const { for (auto m : picked) if (m != 0) return true; return false; }
        Cells targets() const;                                  // the selected cells that play something
        void clearPicked() { picked = {}; anchorLayer = anchorCell = -1; }
        int anchorLayer = -1, anchorCell = -1;                  // where a Shift + click starts
        // Selected cuts being dragged to the side
        int moveLayer = -1, moveFrom = -1, movedBy = 0, movedLayers = 0;
        bool startedCopy = false, onlyThis = false;             // dragged with Ctrl: a copy, also onto other layers. onlyThis: it was not one of the selected ones
        bool moveCopy = false, hasMoved = false, pickOff = false, pickOne = false;       // pickOff, pickOne: what the click does if it does not become a drag
        Cells moving {}, pickedBefore {};
        std::array<std::array<Cut, fillCells>, maxLayers> beforeMove {};
        // Right-click or right-drag: every cell the mouse passes falls silent
        bool erasing = false;
        juce::Point<int> erasedTo;
        void eraseCuts (juce::Point<int>);
        void startMove (Spot);
        enum class Way { open, sideways, upDown } way = Way::open;     // decided by the first few pixels: move, or strength
        void moveCuts (const juce::MouseEvent&);
        void setStrength (int by);
        std::array<float, maxLayers> light {};
        std::array<int, maxLayers> seen {};
        struct Peaks { LoopPtr of; std::vector<float> values; };
        static constexpr int peaksPerStep = 10;
        std::array<Peaks, maxLayers> peaks;
    };

    // The pages for cymbals and for risers: rows of sounds over one bar, the one after every n-th bar line
    struct CornerView : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
    {
        CornerView (SpliceDrumPadEditor&, int corner);
        static constexpr int headWidth = FillView::headWidth, headerHeight = 40, rulerHeight = 20, footerHeight = 32;
        enum Zone { name, star, dice, mute, solo, cells, none, add, addDice };
        struct Spot { int row = -1; Zone zone = none; int cell = -1; };
        const Corner& data() const { return ed.proc.project().corners[(size_t) corner]; }
        bool byNote() const { return corner == 1 && ed.endsWithNotes(); }
        int rows() const { return data().numRows(); }
        bool hasAddRow() const { return rows() < maxRows; }
        int slot (int r) const { return cornerSlot (corner, r); }
        juce::Rectangle<int> row (int r) const;
        juce::Rectangle<int> icon (int r, Zone) const;
        juce::Rectangle<float> cell (int r, int c) const;
        Spot find (juce::Point<int>) const;
        void resized() override;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        juce::String getTooltip() override;
        bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("sample:"); }
        void itemDragMove (const SourceDetails& d) override { const auto s = find (d.localPosition); dropRow = s.zone == add || s.zone == addDice ? rows() : s.row; repaint(); }
        void itemDragExit (const SourceDetails&) override { dropRow = -1; repaint(); }
        void itemDropped (const SourceDetails&) override;
        void refresh();
        void rowMenu (int r);
        void addRow();
        void addRandom();
        void chose (int r, const juce::String& done);
        void setStep (int r, int c, int vel) { ed.proc.edit ([&] (Project& p) { p.corners[(size_t) corner].rows[(size_t) r].steps[(size_t) c] = (juce::uint8) juce::jlimit (0, 127, vel); }, "corner"); }

        SpliceDrumPadEditor& ed;
        const int corner;
        juce::ToggleButton withFill { "Right after the fill" };
        juce::OwnedArray<juce::TextButton> every;
        juce::Label everyLabel, barsLabel;
        juce::TextButton copyRow { "Copy layer" }, removeRow { "Remove" };
        juce::Rectangle<int> note;
        int dropRow = -1;
        // what the mouse is doing with the steps
        enum class Doing { nothing, painting, erasing, holding, moving, copying, strength } doing = Doing::nothing;     // holding: a step that is on, the direction is still open
        int heldRow = -1, heldCell = -1, heldVel = 0;
        int copyRowTo = -1, copyCellTo = -1;                    // Ctrl + drag: where the copy is now
        Corner beforeCopy;
        std::array<float, maxRows> light {};
        std::array<int, maxRows> seen {};
    };

    // Waveform and knobs of the selected lane
    struct Detail : public juce::Component
    {
        explicit Detail (SpliceDrumPadEditor&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void refresh();
        void mouseDown (const juce::MouseEvent&) override;      // on the waveform: the part for the selected cell of a fill
        void link (Knob&, const juce::String& name, double min, double max, double step, double reset, float Lane::*);

        SpliceDrumPadEditor& ed;
        Knob volume, pan, pitch, start, length;
        juce::TextButton dry { "Make dry" }, full { "Full length" }, reverse { "Reverse" }, asLoop { "Follow tempo" }, loopLength { "Loop: auto" };
        juce::Rectangle<int> wave;
        juce::Path shape;
        SamplePtr shapeOf;
        bool updating = false;
    };

    // Something to drag into the DAW
    struct DragChip : public juce::Component, public juce::SettableTooltipClient
    {
        juce::String text, sub;
        std::function<juce::StringArray()> make;
        std::function<void()> dropped;
        std::function<void (const juce::String&)> failed;
        std::function<bool()> placesItself;                     // true: no files are dragged, the drop is handled by 'place'
        std::function<void()> place;
        bool busy = false, placing = false;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { busy = placing = false; }
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
    };

    void selectLane (int lane, bool showKind = true);
    void useSample (const SampleInfo&, int lane);
    void message (const juce::String&, bool problem = false);
    Lane laneCopy() const { return proc.project().at (selected); }
    bool isPlaying() const { return proc.playingStep() >= 0 || proc.playingCell() >= 0 || proc.playingCorner (0) >= 0 || proc.playingCorner (1) >= 0; }

    SpliceDrumPadProcessor& proc;
    Look look;
    int selected = 0;                                           // slot
    int inRange (int slot) const;                               // the nearest one that is on the screen

    Browser browser;
    PresetList presets, patternPresets, fillPresets;
    juce::TextButton soundsTab { "Sounds" }, presetsTab { "Sound presets" }, patternsTab { "Pattern presets" };
    enum class Page { sounds, soundPresets, patternPresets };
    void showPage (Page);
    PresetList* visiblePresets() { return presets.isVisible() ? &presets : patternPresets.isVisible() ? &patternPresets : fillPresets.isVisible() ? &fillPresets : nullptr; }
    // Beside each tab: is it heard or not. The same on every page.
    struct SoundButton : public juce::Button
    {
        SoundButton() : juce::Button ("sound") {}
        std::function<void (bool only)> pressed;
        void clicked (const juce::ModifierKeys& m) override { if (pressed) pressed (m.isPopupMenu() || m.isCtrlDown()); }
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };
    std::array<SoundButton, numPages> soundButtons;
    juce::TextButton drumsTab { "Drums" }, fillTab { "Fill" }, cymbalsTab { "Cymbals" }, risersTab { "Risers" };
    juce::TextButton clearSteps { "Clear steps" }, clearAll { "Clear all" };      // the same on every page
    juce::String nothingHeard() const;
    void clearPage (bool soundsToo);
    // For REAPER only: the MIDI on the track of the plug-in as single hits, and where single hits go
    juce::TextButton midiToTracks { "MIDI to tracks" };
    juce::ToggleButton byMidi { "Only on MIDI" };               // on every page, for all of them
    Knob swing;                                                 // of the drums and the fills
    Knob fade;                                                  // on the page of the fill
    juce::ToggleButton existing { "On existing tracks" };
    void layOutMidi();
    bool endsWithNotes() const { return proc.project().byMidi && proc.reaper.available(); }       // the fill and the risers, instead of every few bars
    void showTab (int);                                         // 0 drums, 1 fill, 2 cymbals, 3 risers
    void showFill (bool b) { showTab (b ? 1 : 0); }
    int tab() const { return fill.isVisible() ? 1 : cymbals.isVisible() ? 2 : risers.isVisible() ? 3 : 0; }
    bool inFill() const { return fill.isVisible(); }
    Grid grid;
    FillView fill;
    CornerView cymbals, risers;
    Detail detail;

    void randomSounds();                                        // of the page you see

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void templatesMenu();
    void refreshUpdate();

    juce::SharedResourcePointer<UpdateChecker> updater;
    juce::TextButton updateButton;
    juce::Label updateLabel;

    juce::TextButton play { "Play" }, undo { "Undo" }, redo { "Redo" }, randomAll { "Random sounds" }, templates { "Patterns..." }, addLane { "+ Add lane" };
    juce::OwnedArray<juce::TextButton> patternButtons, barButtons;
    Knob master;
    juce::ToggleButton follow { "Play with DAW" };
    juce::Label bpm, status, patternLabel, barsLabel;
    DragChip midiChip, wavChip, stemsChip;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
    juce::uint32 messageTime = 0;
    bool updating = false;
    int lastStep = -2, lastCell = -2;
    std::array<int, numCorners> lastCorner { { -2, -2 } };
};
