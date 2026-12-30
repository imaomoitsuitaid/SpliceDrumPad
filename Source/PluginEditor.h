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
        juce::ToggleButton favourites { "Favorites only" }, dry { "Dry only" };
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
        void laneMenu (int lane);
        void stepMenu (int lane, int step);

        SpliceDrumPadEditor& ed;
        int dropLane = -1, paintLane = -1, lastPainted = -1, velStep = -1, velStart = 0;
        bool painting = false, erasing = false;
        std::array<float, maxLanes> light {};
        std::array<int, maxLanes> seen {};
    };

    // The other page of the right side: a fill before the bar line, made of layers that can be cut up
    struct FillView : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
    {
        explicit FillView (SpliceDrumPadEditor&);
        static constexpr int headWidth = 278, headerHeight = 66, rulerHeight = 20, footerHeight = 32;
        enum Zone { name, star, dice, shuffle, reset, mute, solo, cells, none };
        struct Spot { int layer = -1; Zone zone = none; int cell = -1; };
        juce::Rectangle<int> row (int layer) const;
        juce::Rectangle<int> icon (int layer, Zone) const;
        juce::Rectangle<float> cell (int layer, int cell) const;    // cell: 0..31, see Fill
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
        void itemDragMove (const SourceDetails& d) override { dropLayer = find (d.localPosition).layer; dropEnd = findEnd (d.localPosition).end; repaint(); }
        void itemDragExit (const SourceDetails&) override { dropLayer = dropEnd = -1; repaint(); }
        void itemDropped (const SourceDetails&) override;
        void refresh();
        void cutMenu (int layer, int cell);
        void layerMenu (int layer);
        bool canReset (int layer) const;
        void silence();                                         // the selected cell
        void setPart (int part);                                // of the sample, for the selected cell
        Cut* selectedCut (Project&) const;                      // nullptr if none is selected
        int layer() const { return juce::jlimit (0, maxLayers - 1, ed.selected - firstLayer); }

        SpliceDrumPadEditor& ed;
        juce::OwnedArray<juce::TextButton> fills, every, lengths;
        juce::ToggleButton on { "Play this fill" }, stopDrums { "Drums stop during the fill" }, byMidi { "Only on MIDI notes" };
        juce::TextButton plain { "Uncut" }, random { "Random cuts" }, stutter { "Stutter" }, clearAll { "Clear fill" };
        juce::TextButton addRow { "+ Layer" }, copyRow { "Copy layer" }, removeRow { "Remove" };
        int rows() const { return ed.proc.project().fill().numLayers(); }
        void chose (int layer, const juce::String& done);       // after adding, copying or removing one
        void copyLayer (int layer);
        void removeLayer (int layer);
        // The corner behind the bar line: cymbals and FX for the bar that follows
        enum class EndZone { none, name, dice, mute, solo, lead, beat };
        struct EndSpot { int end = -1; EndZone zone = EndZone::none; int beat = -1; };
        int endsWidth() const { return juce::jlimit (140, 230, (getWidth() - headWidth) * 3 / 10); }
        juce::Rectangle<int> endsArea() const;                  // with its title
        int endRows() const { return juce::jmin (maxEnds, ed.proc.project().fill().numEnds() + 1); }      // the last one is for the next sound
        juce::Rectangle<int> endRow (int end) const;
        juce::Rectangle<int> endIcon (int end, EndZone) const;
        juce::Rectangle<float> endCell (int end, int beat) const;   // beat -1: leads to the bar line
        EndSpot findEnd (juce::Point<int>) const;
        void paintEnds (juce::Graphics&);
        void endMenu (int end);
        void setBeat (int end, int beat, int vel, bool drag = false);
        int dropEnd = -1, pressedEnd = -1, pressedBeat = -1, pressedVel = 0;
        bool beatDragged = false;
        std::array<float, maxEnds> endLight {};
        std::array<int, maxEnds> endSeen {};
        juce::Rectangle<int> note;
        juce::Label everyLabel, barsLabel, lengthLabel;
        int current = -1, dropLayer = -1, paintLayer = -1, lastPainted = -1;      // current: the selected cell
        // Several selected cells: Ctrl + click one by one, Shift + click all up to there, also over several layers. One bit per cell.
        using Cells = std::array<juce::uint32, maxLayers>;
        Cells picked {};
        static bool has (const Cells& p, int layer, int cell) { return (p[(size_t) layer] >> cell & 1u) != 0; }
        static void put (Cells& p, int layer, int cell, bool yes = true) { auto& m = p[(size_t) layer]; m = yes ? m | 1u << cell : m & ~(1u << cell); }
        bool several() const { for (auto m : picked) if (m != 0) return true; return false; }
        Cells targets() const;                                  // the selected cells that play something
        void clearPicked() { picked = {}; anchorLayer = anchorCell = -1; }
        int anchorLayer = -1, anchorCell = -1;                  // where a Shift + click starts
        // Selected cuts being dragged to the side
        int moveLayer = -1, moveFrom = -1, movedBy = 0;
        bool moveCopy = false, hasMoved = false, pickOff = false, pickOne = false;       // pickOff, pickOne: what the click does if it does not become a drag
        Cells moving {}, pickedBefore {};
        std::array<std::array<Cut, fillCells>, maxLayers> beforeMove {};
        // Ctrl + click or drag: every cell the mouse passes falls silent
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
    int inRange (int slotOfFill) const;                         // the nearest one that is on the screen
    void useSample (const SampleInfo&, int lane);
    void message (const juce::String&, bool problem = false);
    Lane laneCopy() const { return proc.project().at (selected); }
    bool isPlaying() const { return proc.playingStep() >= 0 || proc.playingCell() >= 0; }

    SpliceDrumPadProcessor& proc;
    Look look;
    int selected = 0, lastLane = 0, lastLayer = firstLayer;     // slots

    Browser browser;
    PresetList presets, patternPresets, fillPresets;
    juce::TextButton soundsTab { "Sounds" }, presetsTab { "Sound presets" }, patternsTab { "Pattern presets" };
    enum class Page { sounds, soundPresets, patternPresets };
    void showPage (Page);
    PresetList* visiblePresets() { return presets.isVisible() ? &presets : patternPresets.isVisible() ? &patternPresets : fillPresets.isVisible() ? &fillPresets : nullptr; }
    juce::TextButton drumsTab { "Drums" }, fillTab { "Fill" };
    void showFill (bool);
    bool inFill() const { return fill.isVisible(); }
    Grid grid;
    FillView fill;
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

    juce::TextButton play { "Play" }, undo { "Undo" }, redo { "Redo" }, randomAll { "Random sounds" }, templates { "Patterns..." }, clear { "Clear" }, addLane { "+ Add lane" };
    juce::OwnedArray<juce::TextButton> patternButtons, barButtons;
    Knob swing, master;
    juce::ToggleButton follow { "Play with DAW" }, existing { "On existing tracks" };       // existing: for the drag of single hits, REAPER only
    juce::Label bpm, status, patternLabel, barsLabel;
    DragChip midiChip, wavChip, stemsChip;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
    juce::uint32 messageTime = 0;
    bool updating = false;
    int lastStep = -2, lastCell = -2;
};
