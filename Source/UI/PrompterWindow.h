#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../AppData.h"

namespace ldd
{
/*
 * PROMPTER TESTI
 * Finestra separata (spostabile su un secondo monitor, anche a schermo
 * intero) che mostra il testo del brano corrente e lo fa scorrere con la
 * riproduzione. Il testo e' del brano (Song::lyrics, salvato nel progetto);
 * l'aspetto della finestra e' del PC (prompter.json nella cartella dati),
 * perche' dipende da monitor e distanza di lettura, non dalla scaletta.
 *
 * Sintassi del testo (tutta facoltativa):
 *   [01:23] riga        riga sincronizzata: il prompter ci arriva a 1:23
 *   [Ritornello]        intestazione di sezione (evidenziata)
 *   # nota              nota di regia (ambra, piu' piccola)
 * Senza tempi il testo scorre in proporzione alla durata del brano.
 */

// Aspetto e posizione della finestra: per-PC, non nel progetto.
struct PrompterLook
{
    float fontSize = 64.0f;
    int scheme = 0;            // vedi getPrompterSchemes()
    bool mirror = false;       // specchiato orizzontale (vetro teleprompter)
    bool upperCase = false;
    bool showHeader = true;    // titolo, successivo, tempo, barra
    bool autoScroll = true;    // false = solo manuale (rotella/frecce/MIDI)
    bool centred = true;       // testo centrato (false = allineato a sinistra)
    bool classicFont = true;   // carattere di sistema (piu' leggibile) invece del VT323 retro
    float readingLine = 0.30f; // altezza della riga di lettura (frazione)
    juce::String windowBounds; // Rectangle<int>::toString(), vuoto = automatico
    bool fullScreen = false;

    juce::var toVar() const;
    static PrompterLook fromVar (const juce::var&);
    static juce::File getFile();
    static PrompterLook load();
    void save() const;
};

struct PrompterScheme
{
    const char* name;
    juce::Colour background, text, current, section, cue;
};

const std::vector<PrompterScheme>& getPrompterSchemes();

struct PrompterLine
{
    enum class Kind { lyric, section, cue, blank };
    juce::String text;
    double timeSec = -1.0;   // >= 0 solo per righe sincronizzate [mm:ss]
    Kind kind = Kind::lyric;
};

std::vector<PrompterLine> parsePrompterText (const juce::String& text);
juce::String formatPrompterTime (double seconds);   // "mm:ss.cc" per i tag

// Cio' che la finestra principale comunica al prompter ~30 volte al secondo.
struct PrompterState
{
    int songIndex = -1;          // -1 = nessun brano caricato
    juce::String title, nextTitle, lyrics;
    double posSec = 0.0, lenSec = 0.0;
    bool playing = false;
};

//==============================================================================
// Area di lettura: disegna e fa scorrere il testo.
class PrompterView : public juce::Component
{
public:
    explicit PrompterView (PrompterLook& lookToUse);

    void setState (const PrompterState&);
    void lookChanged();                 // font/colori/maiuscole cambiati
    void nudgeLines (float lines);      // spostamento manuale (+ = avanti)
    void resetNudge();
    void animate();                     // chiamato dal timer della finestra

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct LaidOutLine
    {
        juce::GlyphArrangement glyphs;
        float top = 0.0f, height = 0.0f;
    };

    PrompterLook& look;
    PrompterState state;
    juce::String lastLyrics;
    int lastSongIndex = -2;
    std::vector<PrompterLine> lines;
    std::vector<LaidOutLine> layout;
    float contentHeight = 0.0f;
    bool hasTimedLines = false;
    int timedCount = 0;
    float nudgePx = 0.0f;
    float shownY = 0.0f;        // posizione animata (pixel del contenuto alla riga di lettura)
    bool snapNext = true;       // al cambio brano salta senza animazione
    int currentLine = -1;

    juce::Rectangle<int> headerArea, textArea;

    void relayout();
    float targetY() const;
    int lineAtY (float y) const;
    float lineHeightGuess() const;
};

//==============================================================================
// Editor del testo (dentro la finestra prompter).
class PrompterEditor : public juce::Component
{
public:
    PrompterEditor();

    std::function<void (const juce::String&)> onSave;
    std::function<void()> onCancel;
    std::function<double()> getPlayheadSeconds;
    std::function<void()> onPlayPause;

    // Tempo del brano mostrato nell'editor (aggiornato ~30 volte al secondo).
    void setPlayhead (double posSec, bool playing);

    void startEditing (const juce::String& songTitle, const juce::String& text);
    void insertTimeAtCaretLine();
    juce::String getText() const { return editor.getText(); }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Label heading, help, clock;
    juce::TextEditor editor;
    juce::TextButton saveButton { "SALVA" }, cancelButton { "ANNULLA" },
                     stampButton { "INSERISCI TEMPO (F2)" }, clearTimesButton { "TOGLI TEMPI" },
                     sectionButton { "+ SEZIONE" }, playButton { "PLAY (F5)" };
    bool lastPlaying = false;

    void removeAllTimes();
};

//==============================================================================
class PrompterWindow : public juce::DocumentWindow,
                       private juce::Timer
{
public:
    PrompterWindow();
    ~PrompterWindow() override;

    // Chiamati dalla finestra principale
    void setState (const PrompterState&);
    void openEditor();                       // modifica il testo del brano corrente
    bool isEditing() const;
    // Inserisce il tempo nel verso sotto il cursore se l'editor e' aperto
    // (usato anche dalla finestra principale: F2 funziona da entrambe).
    bool stampTimeIfEditing();

    // songTitle = titolo al momento dell'apertura (verifica se la scaletta
    // e' stata riordinata mentre si scriveva).
    std::function<void (int songIndex, const juce::String& songTitle,
                        const juce::String& lyrics)> onLyricsEdited;
    std::function<void (TransportCommand)> onTransport;

    void closeButtonPressed() override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::BorderSize<int> getBorderThickness() const override;
    void moved() override;
    void resized() override;

    void setPrompterFullScreen (bool);
    void moveToNextDisplay();

private:
    class Content;
    PrompterLook look;
    PrompterState state;
    Content* content = nullptr;      // posseduto dalla finestra (setContentOwned)
    juce::Rectangle<int> normalBounds;
    bool prompterFullScreen = false;
    bool restoring = true;           // niente salvataggi durante la costruzione
    int saveCountdown = 0;           // salvataggio differito dopo spostamenti
    int editingSongIndex = -1;
    juce::String editingSongTitle;

    void finishEditing (bool save, const juce::String& text);
    void timerCallback() override;
    void scheduleSave();
    void placeInitially();

    JUCE_DECLARE_NON_COPYABLE (PrompterWindow)
};
}
