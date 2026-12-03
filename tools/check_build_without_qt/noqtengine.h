/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2026 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

//! The engraving engine without Qt, behind a plain C++ interface.
//!
//! This header deliberately includes nothing from MuseScore, so UI toolkits
//! (wxWidgets, Win32, ...) can use it without their headers meeting the
//! engine's (macros like wx's `_()` would clash).

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "renderstats.h"

namespace noqt {
struct FontSubstitute {
    std::string missing;   // family a score asks for
    std::string installed; // installed family to use instead
};

struct EngineOptions {
    std::vector<FontSubstitute> substitutes;
    //! Folder laid out like the source tree, holding the engine's resources
    //! (src/engraving/engraving.qrc, data/, fonts...). Empty: the source tree
    //! this was built from.
    std::string resourceRoot;
};

struct EngineInfo {
    size_t systemFontFamilies = 0;
};

//! Registers the engine's services; call once per process before opening documents
bool initEngine(const EngineOptions& options, std::string& error, EngineInfo* info = nullptr);

//! Engraving units per inch (page sizes are in these units)
constexpr double UNITS_PER_INCH = 1200.0;

struct PageInfo {
    double width = 0.0;  // engraving units
    double height = 0.0;
    size_t systems = 0;
    size_t measures = 0;
};

//! A rectangle on a page, in engraving units, page coordinates
struct PageRect {
    size_t page = 0;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

//! Editing commands, as in MuseScore (the UI decides which keys run them)
enum class Command {
    // Selection
    NextChord, PrevChord, NextMeasure, PrevMeasure,   // move the selection (and note input position)
    UpInChord, DownInChord,                           // note above/below in the chord
    NextStaff, PrevStaff,
    ExtendNextChord, ExtendPrevChord, ExtendNextMeasure, ExtendPrevMeasure, // range selection
    Escape,                                           // leave note input, else clear the selection

    // Changing the selection (also in note input: the note just entered)
    PitchUp, PitchDown, OctaveUp, OctaveDown,         // chromatic
    Delete,                                           // notes become rests
    Sharp, Flat, Natural,                             // toggles; in note input, for the next note
    Tie, Dot,
    Voice1, Voice2, Voice3, Voice4,                   // move the selection / note input to a voice

    // Durations: the selection, or the next note in note input
    Duration64, Duration32, Duration16, Duration8, Duration4, Duration2, Duration1, DurationBreve,

    // Note input
    ToggleNoteInput,
    NoteC, NoteD, NoteE, NoteF, NoteG, NoteA, NoteB,  // enter a note (starts note input if needed)
    ChordC, ChordD, ChordE, ChordF, ChordG, ChordA, ChordB, // add the note to the current chord
    Rest,                                             // enter a rest (outside note input: selection to rests)

    // Measures
    AppendMeasure,                                    // one measure at the end of the score
    InsertMeasure,                                    // one measure before the selection
    DeleteMeasures,                                   // the measures of the selection

    // Clipboard (inside the composer; MuseScore's copy format)
    Copy, Cut, Paste,
    SelectAll,
    RepeatSelection,                                  // the selection again after itself (in note input: the last chord)

    // Notation
    Slur,                                             // from the selection; in note input, started or ended
    Flip,                                             // stems, ties, slurs: the other way
    DoubleSharp, DoubleFlat,
    Tuplet2, Tuplet3, Tuplet4, Tuplet5, Tuplet6, Tuplet7, Tuplet8, Tuplet9, // duplet ... nonuplet
    DoubleDuration, HalveDuration,                    // the selection, or the next note in note input

    // Systems and measures (first and last of this group: see Impl::isEditingCommand)
    SystemBreak, PageBreak,                           // toggles, after the selected measure(s)
    SplitMeasure, SplitMeasureSystemBreak,            // before the selected note or rest
    JoinMeasures,
    TimeDelete,                                       // the selected range, closing the gap
    MarkChorusStart,                                  // the fork's chorus tag
    Implode,                                          // the selected staves onto the first
    DoubleStem,                                       // the fork's: both voices on one note

    // Look and selection
    ToggleVisible,
    BreakBeams, AutoBeams,                            // in note input, BreakBeams toggles it for the next notes
    SelectSimilar, SelectSimilarStaff,
    FillTitleFrame,                                   // from the score's properties
};

//! How a click selects: alone, added to the selection (Ctrl), or as a range up to it (Shift)
enum class SelectMode { Single, Add, Range };

//! Split Measures At...: each selected measure into two
struct SplitMeasuresOptions {
    int amount = 1;             // amount x 1/unit notes
    int unit = 4;
    bool fromEnd = true;        // counted from the end of the measure
    bool systemBreak = true;    // between the two parts
    bool excludeSecondFromCount = true;
};

//! A new score (File > New): a template score emptied and given these settings, as
//! MuseScore's New Score wizard does. The template keeps its staves, style and title
//! frame, with its formatting; the title, composer and lyricist given replace the
//! frame's texts, and empty ones keep the template's.
struct NewScoreOptions {
    std::string templatePath;   // a .mscz or .mscx; empty: MuseScore's SATB closed score template
    std::string title;
    std::string composer;
    std::string lyricist;
    int keyFifths = 0;          // -7 (7 flats) to 7 (7 sharps)
    int timeNumerator = 4;
    int timeDenominator = 4;
    int measures = 16;          // not counting the pickup
    //! A pickup measure before them, e.g. 1/4; 0: none. The last measure is then shortened
    //! by as much, so the two make a whole measure.
    int pickupNumerator = 0;
    int pickupDenominator = 4;
    enum class Paper {
        Template,               // the template's page size
        Letter,
        A4,
    };
    Paper paper = Paper::Template;
};

//! A template's key and time signature (from its first measure), as defaults for a new score
bool readTemplateDefaults(const std::string& templatePath, NewScoreOptions& options, std::string& error);

//! What a note input toolbar shows pressed, as MuseScore's: in note input, the
//! input state; otherwise what the selection has in common
struct InputStatus {
    bool noteInput = false;
    Command duration = Command::Duration4;
    bool hasDuration = false;   // false: none in common (or nothing selected)
    int dots = 0;
    enum class Accidental {
        None, Sharp, Flat, Natural, DoubleSharp, DoubleFlat,
    };
    Accidental accidental = Accidental::None;
    bool rest = false;          // only rests selected (in note input: rest mode)
    bool tie = false;           // the selected notes are all tied to the next
    bool slur = false;          // in note input: a slur follows the notes entered
    int voice = -1;             // 0-3; -1: none in common
};

//! A file among the engine's resources, by its path in the source tree
//! (e.g. "src/framework/ui/data/MusescoreIcon.ttf")
std::string resourcePath(const std::string& relative);

//! Renders one glyph of a font file as 8-bit coverage (0 = transparent), its ink
//! centred in a box x box square, at pixelSize (scaled down to fit if needed).
//! For toolbar icons from MuseScore's icon font.
bool renderGlyph(const std::string& fontPath, uint32_t codepoint, int pixelSize, int box, std::vector<uint8_t>& coverage);

//! Where the next note goes in note input, drawn by the UI
struct InputCursor {
    bool visible = false;
    PageRect rect;
    int voice = 0;   // 0-3
};

//! A note to sound: times in seconds from where playback starts; tied notes are one
struct PlayNote {
    double start = 0.0;
    double duration = 0.0;
    int pitch = 60;     // MIDI pitch, as played (60 = middle C)
    int staff = 0;
    int voice = 0;
};

//! Where the music is at a time: a line through the system at a chord's position,
//! for a playback cursor
struct PlayPosition {
    double time = 0.0;
    PageRect cursor;    // width 0: a vertical line
};

//! A beat, for a metronome and to tell where the music is
struct PlayBeat {
    double time = 0.0;
    double duration = 0.0;
    int measure = 1;    // its number, from 1
    int beat = 1;       // in the measure, from 1
};

//! The score as it sounds: repeats played out, the tempo marks applied
struct Playback {
    std::vector<PlayNote> notes;
    std::vector<PlayPosition> positions; // in time order
    std::vector<PlayBeat> beats;         // in time order
    double length = 0.0;
    double start = 0.0;     // where the selection starts (the first time it is played); 0 without one
    double rangeEnd = 0.0;  // where a range selection ends; 0: no range
};

//! How the edited text, or the selected ones, are formatted: for a text toolbar
struct TextFormat {
    bool available = false;     // false: no text is selected
    std::string font;           // empty: not the same for all
    double size = 0.0;          // points; 0: not the same for all
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool subscript = false;
    bool superscript = false;
    int align = -1;             // 0 left, 1 center, 2 right; -1: not the same for all
    bool frame = false;
    int style = -1;             // index into textStyles(); -1: not the same for all, or another
    std::string color = "#000000";
};
//! The names of the text styles a text can have
std::vector<std::string> textStyles();

//! How exportPng() draws a page
struct PictureOptions {
    double dpi = 360.0;
    bool transparent = true;    // the background
    bool grayscale = false;
    bool trim = false;          // only the part of the page with something on it,
    int trimMargin = 0;         // with this many pixels around it
};

//! Convert to Slides: what the dialog starts with, from the score
struct SlidesInfo {
    int lyricLines = 1;         // in the verses
    int linesPerVerse = 1;      // the score's style
    int chorusMeasure = 0;      // where the chorus tag is; 0: none
    bool hasRepeats = false;
};

//! Export Presentation: a slides score (made with Convert to Slides) as a presentation,
//! as tools/hymnal/slides2ppt makes it
struct PresentationOptions {
    bool pptx = true;           // PowerPoint 2007 and later
    bool ppt = false;           // PowerPoint 97-2003
    bool pdf = false;           // a page per slide
    bool png = false;           // a picture per slide (not repeated)
    bool chorusOnce = false;    // the chorus at the end, not after every verse
    double dpi = 300.0;         // of the slide pictures
    std::string font = "Times New Roman"; // of the header and the credits
    double headerSize = 14.0;   // points
    double creditsSize = 9.0;
};

//! As hymnal::SlidesOptions (hymnaltools.h)
struct SlidesOptions {
    int verses = 1;
    int linesPerVerse = 1;
    double width = 7.11;        // inches
    double height = 4.0;
    double marginLeftRight = 0.45;
    double marginTop = 0.3;
    double marginBottom = 0.15;
    bool removeBreaks = true;
    bool expandRepeats = true;
    bool removeFrames = true;
    bool newSlidePerVerse = true;
    bool chorusOnNewSlide = true;
    int measuresPerSystem = 0;  // 0: automatic
    bool onlyManualSystemBreaks = false;
    bool slideSpacing = true;
    double staffSpace = 0.064;  // inches; 0: as in the score
    bool hidePageNumbers = true;
    double lyricsSize = 15.0;   // points; 0: as in the score
    bool lyricsBold = true;
    bool evenOutLyrics = false;
};

//! A property of the selected elements, for a properties panel
struct Property {
    enum class Kind { Toggle, Number, Choice, Text, Font, Colour, Fraction };  // Fraction: text "n/d"
    std::string id;
    std::string section;        // "General", "Lyrics"...: properties come in order of sections
    std::string label;
    Kind kind = Kind::Toggle;
    bool mixed = false;         // the elements differ; the value is the first one's
    bool isDefault = true;      // as the style (or MuseScore) sets it, for all of them
    // the value, according to the kind
    bool on = false;
    double number = 0.0;
    int choice = -1;            // index into choices; -1: none of them
    std::string text;           // Text, Font: UTF-8; Colour: #rrggbb
    std::vector<std::string> choices;
    double min = 0.0;
    double max = 0.0;
    double step = 1.0;
    int decimals = 0;
    std::string unit;           // "sp", "mm", "%"...
};

//! Notation that can be added to the selection, for an Add menu (and Document::add)
struct Addable {
    std::string id;
    std::string menu;           // the submenu
    std::string label;
    bool inMenu = true;         // or only in the palette
};
std::vector<Addable> addables();

//! The palette, as MuseScore's: sections of cells, each with something to add
struct PaletteSection {
    std::string name;
    int cellWidth = 40;         // pixels, at least
    int cellHeight = 36;
    std::vector<std::string> cells;     // ids of addables()
};
const std::vector<PaletteSection>& paletteSections();
//! Draws a cell's contents as 8-bit coverage (0: nothing there), width x height
void renderPaletteCell(const PaletteSection& section, const std::string& id, int width, int height, std::vector<uint8_t>& coverage);

//! The pages of a style dialog, for Document::styleProperties()
std::vector<std::string> stylePages();

//! The font families scores can use, sorted
std::vector<std::string> fontFamilies();

//! A loaded, laid-out score
class Document
{
public:
    static std::unique_ptr<Document> open(const std::string& path, std::string& error);
    //! A new, unsaved score
    static std::unique_ptr<Document> create(const NewScoreOptions& options, std::string& error);
    ~Document();

    std::string title() const;
    size_t staffCount() const;
    size_t measureCount() const;
    size_t pageCount() const;
    PageInfo page(size_t index) const;

    // --- Editing (the proof of concept: selection, pitch, undo/redo) ---

    //! Selects the topmost selectable element at (x, y) on a page (engraving units,
    //! page coordinates), or else the measure there. Returns false if there is none
    //! (Single: with nothing selected).
    bool selectAt(size_t page, double x, double y, SelectMode mode = SelectMode::Single);
    //! Selects the nth chord (its top note) or rest of a staff's first voice, from 0
    bool selectChordRest(size_t staff, size_t n);
    //! Selects the nth element of a type ("BarLine", "Fermata"...), from 0; for tests
    bool selectElement(const std::string& type, size_t n);
    void clearSelection();
    bool hasSelection() const;
    std::vector<PageRect> selectionRects() const;
    std::string selectionDescription() const;
    //! What is selected, for a context menu: "" (nothing), "range", "list" (several), or one
    //! element's kind: "Note", "Rest", "Slur", "Tie", "Stem", "Beam", "Lyrics", "Text" (other
    //! texts), or its type name ("Fermata", "Dynamic"...)
    std::string selectionKind() const;
    //! Tells selections apart (e.g. two notes of the same pitch); 0: not a single element
    uintptr_t selectionId() const;

    //! Runs a command; false if it doesn't apply now (e.g. nothing selected), so the
    //! UI can use the key for something else (like scrolling)
    bool execute(Command command);
    bool canExecute(Command command) const;
    //! Why the last command did nothing, if there is something to tell (then cleared)
    std::string takeMessage();

    bool canSplitMeasures() const;
    //! The beat unit (4: quarter) of the selected measure
    int selectedMeasureBeatUnit() const;
    bool splitMeasures(const SplitMeasuresOptions& options);

    //! What is drawn besides the printed score: invisible elements (grey), formatting
    //! marks (breaks, the chorus tag...) and frame outlines. All on at first, as in MuseScore.
    void setShown(bool invisible, bool formatting, bool frames);

    //! Adds measures at the end of the score, or before the selection; false if
    //! nothing changed (e.g. nothing selected to insert before)
    bool addMeasures(int count, bool beforeSelection);
    bool deleteSelectedMeasures();

    bool isNoteInputMode() const;
    //! Note input that follows the soprano: notes and rests entered anywhere but the top
    //! staff's voice 1 take the duration of the soprano (that voice) where they go, and
    //! its ties and slurs, so only the pitches need typing. Off at first; a way of
    //! entering, not saved in the score.
    void setFollowSoprano(bool on);
    bool followSoprano() const;
    InputCursor inputCursor() const;
    //! e.g. "Quarter, voice 1, sharp"
    std::string inputStateDescription() const;
    InputStatus inputStatus() const;

    // --- Adding notation ---

    bool canAdd(const std::string& id) const;
    //! Adds it to the selection (a text is then edited); false (see takeMessage()) if it can't be
    bool add(const std::string& id);
    //! Adds it where it is dropped (engraving units, page coordinates)
    bool addAt(const std::string& id, size_t page, double x, double y);
    bool addTimeSignature(int numerator, int denominator);

    // --- Handles: the shape of a slur or tie, a stem's length, a beam's height ---

    //! As MuseScore's edit mode: when one slur, tie, stem or beam is selected, the
    //! squares to drag. A slur or tie has its ends, two curve points, the
    //! shoulder and the middle (moving it all); a stem its end; a beam its ends and middle.
    //! A stem under a beam has none: the beam sets its length.
    struct Handle {
        size_t page = 0;
        double x = 0.0;     // its center, page coordinates
        double y = 0.0;
        bool current = false; // the one the arrow keys move
    };
    std::vector<Handle> handles() const;
    //! The handle within tolerance of a page position; -1: none
    int handleAt(size_t page, double x, double y, double tolerance) const;
    //! Starts dragging a handle (-1: the selected element itself: a slur or tie
    //! moves, a stem's end or a beam moves); false if there is nothing to drag
    bool startHandleDrag(size_t page, double x, double y, int handle);
    void dragHandle(size_t page, double x, double y);
    //! Ends the drag: one undoable step
    void endHandleDrag();
    bool isDraggingHandle() const;
    //! Keys while a slur, tie, stem or beam is selected, as in MuseScore: the arrows
    //! move the current handle 0.1 staff space (Ctrl: 1, Alt: 0.01); Shift+Left and
    //! Shift+Right move a slur's end to the previous or next note (with Ctrl: measure);
    //! Tab and Shift+Tab choose the handle; Home puts it back. False if the key doesn't apply.
    enum class HandleKey { Left, Right, Up, Down, NextHandle, PrevHandle, Home };
    bool handleKey(HandleKey key, bool shift, bool ctrl, bool alt);
    //! The selected elements' shape and position as the layout makes them (Ctrl+R)
    bool canResetShapes() const;
    bool resetShapes();

    // --- Properties of the selection ---

    std::vector<Property> selectionProperties() const;
    //! Gives all selected elements that have the property (by its id) its value; undoable
    bool setSelectionProperty(const Property& property);
    bool resetSelectionProperty(const std::string& id);
    //! Changes when the selection or the score does
    size_t selectionSignature() const;

    // --- Slides ---

    SlidesInfo slidesInfo() const;
    //! Saves a new score for slides: the music once per verse. This score stays as it is.
    bool saveSlides(const SlidesOptions& options, const std::string& path, std::string& error);
    //! A score made with Convert to Slides (it knows which slide is which)
    bool isSlides() const;
    //! The song's title for the presentation's files and headers
    std::string slidesTitle() const;
    //! Writes the presentation into the folder: "Title (16x9).pptx" and so on, and for pictures
    //! "Title - 1-1.png"... `written`: the files' paths.
    bool exportPresentation(const PresentationOptions& options, const std::string& folder, std::vector<std::string>& written,
                            std::string& error);

    // --- Style and page settings, score properties ---

    std::vector<Property> styleProperties(const std::string& page) const;
    //! Settings whose names contain all the words: also those on no page
    std::vector<Property> searchStyles(const std::string& words, size_t limit) const;
    bool setStyleProperty(const Property& property);
    bool resetStyleProperty(const std::string& id);
    //! Changes between these are one undoable step, or all taken back (a dialog's Cancel)
    void beginStyleEdit();
    void endStyleEdit(bool keep);
    //! Style files (.mss), as MuseScore's
    bool loadStyle(const std::string& path, std::string& error);
    bool saveStyle(const std::string& path, std::string& error) const;

    //! Title, composer... (the texts' `id`s are MuseScore's property names)
    std::vector<Property> scoreProperties() const;
    bool setScoreProperties(const std::vector<Property>& properties, bool fillTitleFrame);

    // --- Text editing: lyrics, as in MuseScore ---

    //! Keys that work inside an edited text
    enum class TextKey { Left, Right, Up, Down, Home, End, Backspace, Delete, Enter };
    //! Moves between lyrics while editing one; MuseScore's keys in brackets
    enum class LyricsMove {
        NextWord,       // to the next note, ending the word [Space]
        PrevWord,       // to the previous note [Shift+Space]
        Next,           // to the next note, keeping the syllables [Right at the end of a lyric]
        Prev,           // [Left at the start of a lyric]
        NextSyllable,   // to the next note, with a hyphen [-]
        Melisma,        // to the next note, extending the syllable over it [_]
        VerseUp,        // [Up]
        VerseDown,      // [Down]
        AddVerse,       // a verse below, on the same note [MuseScore's Enter]
        NextVerse,      // the next verse, at its start: where this verse's lyrics begin [Enter]
    };

    //! Lyrics (Ctrl+L): a lyric under the selected note or rest (verse 1, or the
    //! verse of a selected lyric), edited. Ends note input.
    bool startLyrics();
    //! Add D.S. Words: a lyric as startLyrics(), in italics, starting with "D.S. ", with a segno
    //! at its measure if the score has none: the words sung after the D.S., found so by Convert
    //! to Slides
    bool startDSWords();
    //! A new lyric on the song's first note starts with its verse's number (on at first)
    void setAutoVerseNumbers(bool on);
    //! Edits the text at a page position (a double click); false if there is none
    bool editTextAt(size_t page, double x, double y);
    bool isEditingText() const;
    bool isEditingLyrics() const;
    //! A key in the edited text. False if it doesn't apply there, e.g. Left at the
    //! start of a lyric: the UI then moves to the previous lyric (LyricsMove::Prev),
    //! as MuseScore does.
    bool textKey(TextKey key, bool shift, bool ctrl);
    //! Typed characters, inserted at the cursor
    bool insertText(const std::string& utf8);
    bool lyricsMove(LyricsMove move);
    //! In the edited text: puts the cursor at a page position (extend: selects up to
    //! there). False if that isn't in the text.
    bool textClick(size_t page, double x, double y, bool extend);
    //! The mouse dragged: selects up to there, or as near as the text goes
    void textDrag(size_t page, double x, double y);
    void textSelectWord();
    void textSelectAll();
    //! The selected part of the edited text
    std::vector<PageRect> textSelectionRects() const;

    //! Of the edited text (its selected part, or what is typed next), or of the selected texts
    TextFormat textFormat() const;
    enum class TextToggle { Bold, Italic, Underline, Strike, Subscript, Superscript, Frame };
    bool toggleTextFormat(TextToggle what);
    bool setTextFont(const std::string& family);
    bool setTextSize(double points);
    bool setTextAlign(int align);               // as TextFormat::align
    bool setTextColor(const std::string& color); // #rrggbb
    bool setTextStyle(int style);
    //! The text style's own look again
    bool clearTextFormat();

    //! Ends editing; an empty text is removed
    void endEditText();
    //! The text cursor, a thin rectangle; false when not editing
    bool textCursorRect(PageRect& rect) const;

    // --- Playback ---

    //! The whole score
    Playback playback() const;
    //! Where the selection starts, in the same time; 0 without one
    double selectionTime() const;
    //! The pitches of the selected notes' chords, to sound them while editing
    //! (empty for a range or rests)
    std::vector<int> selectedPitches() const;

    //! Changes whenever the score changed and the pages were painted again
    size_t revision() const;
    bool canUndo() const;
    bool canRedo() const;
    bool undo();
    bool redo();

    //! Changed since it was opened or last saved
    bool isModified() const;

    //! Saves the score as .mscz (score and style; no thumbnail)
    bool save(const std::string& path, std::string& error);

    bool writeSvg(size_t page, const std::string& path, RenderStats& stats) const;

    // --- Export (pages from 0; last is included) ---

    bool exportPdf(const std::string& path, size_t firstPage, size_t lastPage, std::string& error) const;
    //! One page as a picture
    bool exportPng(const std::string& path, size_t page, const PictureOptions& options, std::string& error) const;
    bool exportSvg(const std::string& path, size_t page, std::string& error) const;

    //! Renders a page (or the part of it starting at originX/Y, in engraving units)
    //! into a 24-bit RGB buffer. scale: pixels per engraving unit.
    void renderRgb(size_t page, double scale, double originX, double originY,
                   uint8_t* rgb, int width, int height, int stride, RenderStats& stats) const;
    //! Draws the selected elements of a page over a render of it (same arguments) as
    //! MuseScore shows them: in their voice's colour.
    void renderSelection(size_t page, double scale, double originX, double originY,
                         uint8_t* rgb, int width, int height, int stride) const;
    bool isRangeSelection() const;
    //! A range selection's outline: one box per system, around the selected staves
    std::vector<PageRect> rangeRects() const;

private:
    Document();
    struct Impl;
    std::unique_ptr<Impl> m;
};
}
