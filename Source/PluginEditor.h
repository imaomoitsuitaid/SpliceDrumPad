#pragma once
#include "PluginProcessor.h"

class UtauTrackEditor;

struct Look : juce::LookAndFeel_V4
{
    Look();
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
};

// The melody, to look at and to click on: a click on a note opens it for writing
class Roll : public juce::Component, private juce::ScrollBar::Listener
{
public:
    explicit Roll (UtauTrackEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void songChanged();
    void follow (double seconds, bool playing);
    void show (int note);                                   // scrolls there
    void open (int note);
    void close (bool keep, int step);                       // step: 1 = on to the next note, -1 = back
    juce::Rectangle<float> boxOf (int note) const;
    bool isOpen() const { return opened >= 0; }

private:
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void updateBar();
    int noteAt (juce::Point<float>) const;
    UtauTrackEditor& owner;
    juce::ScrollBar bar { false };
    juce::TextEditor field;
    double left = 0, perSecond = 110, head = 0;
    int low = 55, high = 76, opened = -1, selected = -1;
    bool first = true;
};

// One line of the lyric
class Line : public juce::Component
{
public:
    Line (UtauTrackEditor&, int number);
    void update();                                          // from the song, unless it is being written in
    void paint (juce::Graphics&) override;
    void resized() override;
    std::vector<int> notes;
    struct Field : juce::TextEditor { Line* line = nullptr; bool keyPressed (const juce::KeyPress&) override; } field;
    bool lit = false;
private:
    void typed();
    UtauTrackEditor& owner;
    int number, over = 0;
    bool stepTaken = false;
    juce::String shown;
};

class UtauTrackEditor : public juce::AudioProcessorEditor, private juce::ChangeListener, private juce::Timer
{
public:
    explicit UtauTrackEditor (UtauTrack&);
    ~UtauTrackEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    UtauTrack& p;
    Singer::State state;                                    // as of the last change
    std::vector<int> sungIndex;
    bool isBad (int note) const;
    void writeLines (int from, const juce::StringArray& texts);     // several lines at once: pasted
    void goToLine (int number);
    Roll roll { *this };
    juce::OwnedArray<Line> lines;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void fillVoices();
    void chosen();
    juce::String status() const;

    Look look;
    juce::Image picture;
    juce::String pictureOf, voicesShown, statusText;
    juce::ComboBox voice, color, method;
    juce::TextButton undo, redo, rescan, newer;
    juce::Viewport page;
    juce::Component list;
    struct Knob { juce::Slider slider; juce::Label label; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> link; };
    Knob knobs[5];
    std::vector<VoiceInfo> voices;
    std::vector<PhonemizerInfo> methods;
    juce::File newerCore;
    juce::TooltipWindow tips { this, 500 };
};
