#pragma once
#include "PluginProcessor.h"
#include "UpdateChecker.h"

class SpliceDrumPadEditor : public juce::AudioProcessorEditor,
                            public juce::DragAndDropContainer,
                            public juce::FileDragAndDropTarget,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit SpliceDrumPadEditor (SpliceDrumPadProcessor&);
    ~SpliceDrumPadEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override { std::printf ("         [plug-in] asked about %s\n", files.joinIntoString (",").toRawUTF8()); std::fflush (stdout); return files.size() == 1 && UpdateChecker::isCoreFile (files[0]); }
    void filesDropped (const juce::StringArray& files, int, int) override  { std::printf ("         [plug-in] filesDropped, version %s\n", juce::File (files[0]).getVersion().toRawUTF8()); std::fflush (stdout); updater->installFile (juce::File (files[0])); }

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

    // Lanes: name, dice, lock, mute, solo, steps
    struct Grid : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
    {
        explicit Grid (SpliceDrumPadEditor& e) : ed (e) {}
        static constexpr int headWidth = 252, rulerHeight = 20;
        enum Zone { name, dice, lock, mute, solo, steps, none };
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

    // Waveform and knobs of the selected lane
    struct Detail : public juce::Component
    {
        explicit Detail (SpliceDrumPadEditor&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void refresh();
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
        bool busy = false;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { busy = false; }
        void mouseDrag (const juce::MouseEvent&) override;
    };

    void selectLane (int lane, bool showKind = true);
    void useSample (const SampleInfo&, int lane);
    void message (const juce::String&, bool problem = false);
    Lane laneCopy() const { return proc.project().lanes[(size_t) selected]; }

    SpliceDrumPadProcessor& proc;
    Look look;
    int selected = 0;

    Browser browser;
    Grid grid;
    Detail detail;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void templatesMenu();
    void randomSounds();
    void refreshUpdate();

    juce::SharedResourcePointer<UpdateChecker> updater;
    juce::TextButton updateButton;
    juce::Label updateLabel;

    juce::TextButton play { "Play" }, undo { "Undo" }, redo { "Redo" }, randomAll { "Random sounds" }, templates { "Patterns..." }, clear { "Clear" }, addLane { "+ Add lane" };
    juce::OwnedArray<juce::TextButton> patternButtons, barButtons;
    Knob swing, master;
    juce::ToggleButton follow { "Play with DAW" };
    juce::Label bpm, status, patternLabel, barsLabel;
    DragChip midiChip, wavChip, stemsChip;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
    juce::uint32 messageTime = 0;
    bool updating = false;
    int lastStep = -2;
};
