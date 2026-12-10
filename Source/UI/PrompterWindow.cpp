#include "PrompterWindow.h"

namespace ldd
{
//==============================================================================
// Aspetto (per-PC)
//==============================================================================
juce::var PrompterLook::toVar() const
{
    auto* v = new juce::DynamicObject();
    v->setProperty ("fontSize", fontSize);
    v->setProperty ("scheme", scheme);
    v->setProperty ("mirror", mirror);
    v->setProperty ("upperCase", upperCase);
    v->setProperty ("showHeader", showHeader);
    v->setProperty ("autoScroll", autoScroll);
    v->setProperty ("centred", centred);
    v->setProperty ("classicFont", classicFont);
    v->setProperty ("readingLine", readingLine);
    v->setProperty ("windowBounds", windowBounds);
    v->setProperty ("fullScreen", fullScreen);
    return juce::var (v);
}

PrompterLook PrompterLook::fromVar (const juce::var& v)
{
    PrompterLook l;
    if (! v.isObject()) return l;
    auto readBool = [&v] (const char* key, bool& out) { if (v[key].isBool()) out = (bool) v[key]; };
    if (v.hasProperty ("fontSize"))
        l.fontSize = juce::jlimit (20.0f, 240.0f, (float) (double) v["fontSize"]);
    if (v.hasProperty ("scheme"))
        l.scheme = juce::jlimit (0, (int) getPrompterSchemes().size() - 1, (int) v["scheme"]);
    readBool ("mirror", l.mirror);
    readBool ("upperCase", l.upperCase);
    readBool ("showHeader", l.showHeader);
    readBool ("autoScroll", l.autoScroll);
    readBool ("centred", l.centred);
    readBool ("classicFont", l.classicFont);
    if (v.hasProperty ("readingLine"))
        l.readingLine = juce::jlimit (0.1f, 0.8f, (float) (double) v["readingLine"]);
    l.windowBounds = v["windowBounds"].toString();
    readBool ("fullScreen", l.fullScreen);
    return l;
}

juce::File PrompterLook::getFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("DEGI Digital")
        .getChildFile ("prompter.json");
}

PrompterLook PrompterLook::load()
{
    auto f = getFile();
    if (! f.existsAsFile()) return {};
    return fromVar (juce::JSON::parse (f.loadFileAsString()));
}

void PrompterLook::save() const
{
    auto f = getFile();
    f.getParentDirectory().createDirectory();
    // Scrittura atomica: un crash a meta' non lascia un file vuoto.
    juce::TemporaryFile tmp (f);
    if (tmp.getFile().replaceWithText (juce::JSON::toString (toVar(), true)))
        tmp.overwriteTargetFileWithTemporary();
}

const std::vector<PrompterScheme>& getPrompterSchemes()
{
    static const std::vector<PrompterScheme> schemes
    {
        // nome, sfondo, testo, riga corrente, sezioni, note
        { "FOSFORO",       juce::Colour (0xff050805), juce::Colour (0xff2fa65a), juce::Colour (0xff6dff9c),
                           juce::Colour (0xffe8a020), juce::Colour (0xffe8a020) },
        { "BIANCO",        juce::Colours::black,      juce::Colour (0xffb8b8b8), juce::Colours::white,
                           juce::Colour (0xff6ea8ff), juce::Colour (0xffe8a020) },
        { "GIALLO",        juce::Colours::black,      juce::Colour (0xffb09a3a), juce::Colour (0xffffe14a),
                           juce::Colour (0xff38d6c8), juce::Colour (0xffff7a59) },
        { "CHIARO",        juce::Colour (0xfff4f1ea), juce::Colour (0xff5c574c), juce::Colours::black,
                           juce::Colour (0xffb0301f), juce::Colour (0xff8a5a00) },
    };
    return schemes;
}

//==============================================================================
// Parsing del testo
//==============================================================================
namespace
{
// "[mm:ss]" / "[mm:ss.cc]" / "[m:ss]" -> secondi; -1 se non e' un tempo.
double parseTimeTag (const juce::String& inner)
{
    if (! inner.containsChar (':') || ! inner.containsOnly ("0123456789:."))
        return -1.0;
    auto mins = inner.upToFirstOccurrenceOf (":", false, false);
    auto secs = inner.fromFirstOccurrenceOf (":", false, false);
    if (mins.isEmpty() || secs.isEmpty() || secs.containsChar (':'))
        return -1.0;
    return mins.getIntValue() * 60.0 + secs.getDoubleValue();
}

// Rimuove i tag di tempo iniziali; restituisce il primo tempo trovato.
juce::String stripLeadingTimes (juce::String line, double& firstTime)
{
    firstTime = -1.0;
    for (;;)
    {
        auto t = line.trimStart();
        if (! t.startsWithChar ('[')) return line;
        const int close = t.indexOfChar (']');
        if (close < 0) return line;
        const double sec = parseTimeTag (t.substring (1, close));
        if (sec < 0.0) return line;
        if (firstTime < 0.0) firstTime = sec;
        line = t.substring (close + 1);
    }
}
}

std::vector<PrompterLine> parsePrompterText (const juce::String& text)
{
    std::vector<PrompterLine> out;
    juce::StringArray raw;
    raw.addLines (text);

    for (auto& r : raw)
    {
        PrompterLine line;
        double t = -1.0;
        auto body = stripLeadingTimes (r, t).trim();
        line.timeSec = t;

        if (body.isEmpty())
        {
            if (t >= 0.0) { line.kind = PrompterLine::Kind::lyric; }   // riga vuota a tempo: pausa
            else           { line.kind = PrompterLine::Kind::blank; }
        }
        else if (body.startsWithChar ('#'))
        {
            line.kind = PrompterLine::Kind::cue;
            body = body.substring (1).trim();
        }
        else if (body.startsWithChar ('[') && body.endsWithChar (']'))
        {
            auto inner = body.substring (1, body.length() - 1).trim();
            // Metadati LRC ([ar:Artista], [ti:Titolo], [offset:...]): ignorati.
            if (inner.containsChar (':') && inner.upToFirstOccurrenceOf (":", false, false)
                                                .containsOnly ("abcdefghijklmnopqrstuvwxyz"))
                continue;
            line.kind = PrompterLine::Kind::section;
            body = inner;
        }
        line.text = body;
        out.push_back (std::move (line));
    }

    // Togli righe vuote in coda (il testo finisce sull'ultima riga vera).
    while (! out.empty() && out.back().kind == PrompterLine::Kind::blank)
        out.pop_back();
    return out;
}

// Carattere del prompter: "classico" = carattere di sistema senza grazie, molto
// leggibile a distanza; altrimenti il carattere dell'app (VT323 retro).
static juce::Font prompterFont (const PrompterLook& look, float size, const juce::String& style)
{
    auto opts = juce::FontOptions().withHeight (size).withStyle (style);
   #if JUCE_WINDOWS
    if (look.classicFont) opts = opts.withName ("Segoe UI");
   #else
    juce::ignoreUnused (look);
   #endif
    return juce::Font (opts);
}

juce::String formatPrompterTime (double seconds)
{
    seconds = juce::jmax (0.0, seconds);
    const int cs = juce::roundToInt (seconds * 100.0);
    return juce::String::formatted ("%02d:%02d.%02d", cs / 6000, (cs / 100) % 60, cs % 100);
}

//==============================================================================
// PrompterView
//==============================================================================
PrompterView::PrompterView (PrompterLook& l) : look (l)
{
    setOpaque (true);
    setInterceptsMouseClicks (true, false);
}

void PrompterView::setState (const PrompterState& s)
{
    const bool songChanged = s.songIndex != lastSongIndex;
    const bool textChanged = s.lyrics != lastLyrics;

    // Lo spostamento manuale (rotella/frecce) vale solo fino al prossimo
    // salto della testina: riavvio, stop, click sulla timeline. Senza questo,
    // chi a fine brano riportava su il testo con la rotella lo ritrovava
    // bloccato al riavvio (l'offset annullava lo scorrimento).
    const double jump = s.posSec - state.posSec;
    const bool restarted = s.posSec < 0.5 && state.posSec > 1.0;
    if (! songChanged && (restarted || (look.autoScroll && std::abs (jump) > 1.5)))
        nudgePx = 0.0f;
    state = s;

    if (songChanged)
    {
        lastSongIndex = s.songIndex;
        nudgePx = 0.0f;
        snapNext = true;
    }
    if (songChanged || textChanged)
    {
        lastLyrics = s.lyrics;
        lines = parsePrompterText (s.lyrics);

        // Tempi inutilizzabili (tipico: INSERISCI TEMPO premuto a brano
        // fermo -> tutti 00:00): un tempo non crescente viene ignorato e, se
        // non resta almeno un tempo > 0, lo scorrimento torna proporzionale
        // invece di saltare alla fine e restare fermo.
        double lastT = -1.0;
        int usable = 0;
        for (auto& l : lines)
        {
            if (l.timeSec < 0.0) continue;
            if (l.timeSec <= lastT) { l.timeSec = -1.0; continue; }
            lastT = l.timeSec;
            if (l.timeSec > 0.0) ++usable;
        }
        hasTimedLines = usable > 0;
        if (! hasTimedLines)
            for (auto& l : lines) l.timeSec = -1.0;
        timedCount = 0;
        for (auto& l : lines) if (l.timeSec >= 0.0) ++timedCount;
        relayout();
        repaint();
    }
}

void PrompterView::lookChanged()
{
    relayout();
    snapNext = true;
    repaint();
}

void PrompterView::nudgeLines (float n)
{
    nudgePx += n * lineHeightGuess();
    // Non uscire dal testo (in su: fino all'inizio; in giu': fino alla fine).
    const float base = targetY() - nudgePx;
    nudgePx = juce::jlimit (-base, juce::jmax (0.0f, contentHeight - base), nudgePx);
}

void PrompterView::resetNudge() { nudgePx = 0.0f; }

float PrompterView::lineHeightGuess() const { return look.fontSize * 1.25f; }

void PrompterView::resized()
{
    auto area = getLocalBounds();
    headerArea = look.showHeader ? area.removeFromTop (84) : juce::Rectangle<int>();
    textArea = area;
    relayout();
}

void PrompterView::relayout()
{
    layout.clear();
    layout.resize (lines.size());
    contentHeight = 0.0f;

    const float pad = juce::jmax (24.0f, (float) textArea.getWidth() * 0.06f);
    const float width = juce::jmax (50.0f, (float) textArea.getWidth() - 2.0f * pad);
    const auto just = look.centred ? juce::Justification::horizontallyCentred
                                   : juce::Justification::left;
    float y = 0.0f;

    for (size_t i = 0; i < lines.size(); ++i)
    {
        auto& src = lines[i];
        auto& dst = layout[i];
        dst.top = y;

        if (src.kind == PrompterLine::Kind::blank)
        {
            dst.height = look.fontSize * 0.55f;
            y += dst.height;
            continue;
        }

        float size = look.fontSize;
        juce::String style = "Bold";
        if (src.kind == PrompterLine::Kind::section) size *= 0.55f;
        if (src.kind == PrompterLine::Kind::cue)     { size *= 0.42f; style = "Italic"; }

        auto font = prompterFont (look, size, style);
        auto text = src.text;
        if (src.kind == PrompterLine::Kind::section) text = text.toUpperCase();
        else if (look.upperCase && src.kind == PrompterLine::Kind::lyric) text = text.toUpperCase();
        if (text.isEmpty()) text = juce::String::fromUTF8 ("\xe2\x80\xa6");   // pausa a tempo: "…"

        const float leading = size * 0.12f;
        dst.glyphs.addJustifiedText (font, text, pad, font.getAscent(), width, just, leading);
        auto box = dst.glyphs.getBoundingBox (0, -1, true);
        dst.height = juce::jmax (box.getBottom(), font.getHeight()) + size * 0.28f;
        y += dst.height;
    }
    contentHeight = y;
}

float PrompterView::targetY() const
{
    if (layout.empty()) return 0.0f;

    const float lastTop = layout.back().top;
    const double pos = state.posSec;
    float y = 0.0f;

    if (hasTimedLines && look.autoScroll)
    {
        // Interpola tra la riga a tempo precedente e la successiva: lo
        // scorrimento e' continuo e ogni riga arriva alla linea di lettura
        // esattamente al suo tempo.
        int prev = -1, next = -1;
        for (int i = 0; i < (int) lines.size(); ++i)
        {
            if (lines[(size_t) i].timeSec < 0.0) continue;
            if (lines[(size_t) i].timeSec <= pos) prev = i;
            else { next = i; break; }
        }

        if (prev < 0)
        {
            const double tNext = lines[(size_t) next].timeSec;
            const float frac = tNext > 0.0 ? (float) juce::jlimit (0.0, 1.0, pos / tNext) : 1.0f;
            y = frac * layout[(size_t) next].top;
        }
        else
        {
            const double t0 = lines[(size_t) prev].timeSec;
            const double t1 = next >= 0 ? lines[(size_t) next].timeSec
                                        : juce::jmax (t0, state.lenSec);
            const float y0 = layout[(size_t) prev].top;
            const float y1 = next >= 0 ? layout[(size_t) next].top : lastTop;
            const float frac = t1 > t0 ? (float) juce::jlimit (0.0, 1.0, (pos - t0) / (t1 - t0)) : 0.0f;
            y = y0 + frac * (y1 - y0);
        }
    }
    else if (look.autoScroll && state.lenSec > 0.0)
    {
        // Nessun tempo nel testo: scorre in proporzione alla durata del brano.
        y = (float) juce::jlimit (0.0, 1.0, pos / state.lenSec) * lastTop;
    }

    return juce::jlimit (0.0f, contentHeight, y + nudgePx);
}

int PrompterView::lineAtY (float y) const
{
    for (int i = (int) layout.size() - 1; i >= 0; --i)
        if (layout[(size_t) i].top <= y + 0.5f)
        {
            // Le righe vuote non diventano "correnti": resta sulla precedente.
            while (i > 0 && lines[(size_t) i].kind == PrompterLine::Kind::blank) --i;
            return i;
        }
    return layout.empty() ? -1 : 0;
}

void PrompterView::animate()
{
    const float target = targetY();
    const float before = shownY;
    if (snapNext) { shownY = target; snapNext = false; }
    else
    {
        shownY += (target - shownY) * 0.3f;
        if (std::abs (target - shownY) < 0.25f) shownY = target;
    }

    int line = lineAtY (shownY + lineHeightGuess() * 0.3f);
    if (hasTimedLines && look.autoScroll && nudgePx == 0.0f)
    {
        // Testo a tempo: la riga evidenziata e' quella del verso che si sta
        // cantando ORA (ultimo tempo raggiunto), non quella sotto la linea.
        int byTime = -1;
        for (int i = 0; i < (int) lines.size(); ++i)
            if (lines[(size_t) i].timeSec >= 0.0 && lines[(size_t) i].timeSec <= state.posSec + 0.05)
                byTime = i;
        if (byTime >= 0) line = byTime;
    }
    const bool lineChanged = line != currentLine;
    currentLine = line;

    if (std::abs (shownY - before) > 0.05f || lineChanged)
        repaint (textArea);
}

void PrompterView::paint (juce::Graphics& g)
{
    const auto& sc = getPrompterSchemes()[(size_t) juce::jlimit (0, (int) getPrompterSchemes().size() - 1,
                                                                  look.scheme)];
    g.fillAll (sc.background);

    // Specchio: tutto il contenuto ribaltato (per il vetro del teleprompter).
    if (look.mirror)
        g.addTransform (juce::AffineTransform::scale (-1.0f, 1.0f)
                            .translated ((float) getWidth(), 0.0f));

    //--------------------------------------------------------------------------
    // Intestazione: brano, successivo, tempo, avanzamento
    if (! headerArea.isEmpty())
    {
        auto h = headerArea.reduced (18, 8);
        auto fmt = [] (double s)
        {
            const int t = (int) juce::jmax (0.0, s);
            return juce::String::formatted ("%d:%02d", t / 60, t % 60);
        };
        g.setColour (sc.text);
        g.setFont (prompterFont (look, 34.0f, "Bold"));
        auto timeArea = h.removeFromRight (380);
        if (state.songIndex >= 0)
            g.drawText (fmt (state.posSec) + "  -" + fmt (state.lenSec - state.posSec),
                        timeArea.removeFromTop (44), juce::Justification::centredRight);

        g.setColour (sc.current);
        g.setFont (prompterFont (look, 32.0f, "Bold"));
        g.drawFittedText (state.songIndex >= 0 ? state.title.toUpperCase() : juce::String ("NESSUN BRANO CARICATO"),
                          h.removeFromTop (40), juce::Justification::centredLeft, 1, 0.7f);
        if (state.nextTitle.isNotEmpty())
        {
            g.setColour (sc.text);
            g.setFont (prompterFont (look, 20.0f, "Regular"));
            g.drawFittedText ("SUCCESSIVO: " + state.nextTitle.toUpperCase(), h.removeFromTop (24),
                              juce::Justification::centredLeft, 1, 0.7f);
        }

        // Modalita' di scorrimento: utile per capire subito se i tempi valgono.
        g.setColour (sc.text.withAlpha (0.8f));
        g.setFont (prompterFont (look, 15.0f, "Regular"));
        const auto mode = ! look.autoScroll ? juce::String ("SCORRIMENTO A MANO")
                        : hasTimedLines     ? "SINCRONIZZATO (" + juce::String (timedCount) + " TEMPI)"
                                            : juce::String ("SCORRIMENTO PROPORZIONALE (NESSUN TEMPO)");
        g.drawText (mode, timeArea.removeFromTop (20), juce::Justification::centredRight);

        auto bar = headerArea.withTrimmedTop (headerArea.getHeight() - 4).toFloat();   // copia: paint non deve modificare headerArea
        g.setColour (sc.text.withAlpha (0.25f));
        g.fillRect (bar);
        if (state.lenSec > 0.0)
        {
            g.setColour (sc.current);
            g.fillRect (bar.withWidth (bar.getWidth()
                                       * (float) juce::jlimit (0.0, 1.0, state.posSec / state.lenSec)));
        }
    }

    //--------------------------------------------------------------------------
    g.reduceClipRegion (textArea);
    const float readY = (float) textArea.getY() + (float) textArea.getHeight() * look.readingLine;

    if (lines.empty())
    {
        g.setColour (sc.text);
        g.setFont (prompterFont (look, juce::jmin (36.0f, look.fontSize * 0.6f), "Regular"));
        g.drawFittedText (state.songIndex < 0
                              ? juce::String ("Carica un brano dalla scaletta.")
                              : juce::String ("Nessun testo per questo brano.\n"
                                              "Premi MODIFICA (tasto E) per scriverlo."),
                          textArea.reduced (30), juce::Justification::centred, 4);
        return;
    }

    // Indicatore della riga di lettura: triangoli ai bordi.
    {
        const float my = readY + lineHeightGuess() * 0.45f;
        const float s = juce::jlimit (8.0f, 22.0f, look.fontSize * 0.2f);
        juce::Path p;
        p.addTriangle ((float) textArea.getX() + 4.0f, my - s, (float) textArea.getX() + 4.0f, my + s,
                       (float) textArea.getX() + 4.0f + s * 1.2f, my);
        p.addTriangle ((float) textArea.getRight() - 4.0f, my - s, (float) textArea.getRight() - 4.0f, my + s,
                       (float) textArea.getRight() - 4.0f - s * 1.2f, my);
        g.setColour (sc.current.withAlpha (0.55f));
        g.fillPath (p);
    }

    const float offset = readY - shownY;
    const auto clip = g.getClipBounds().toFloat();
    for (size_t i = 0; i < layout.size(); ++i)
    {
        const auto& l = layout[i];
        const float y = offset + l.top;
        if (y + l.height < clip.getY() || y > clip.getBottom()) continue;
        if (lines[i].kind == PrompterLine::Kind::blank) continue;

        juce::Colour c;
        switch (lines[i].kind)
        {
            case PrompterLine::Kind::section: c = sc.section; break;
            case PrompterLine::Kind::cue:     c = sc.cue; break;
            default:                          c = (int) i == currentLine ? sc.current : sc.text; break;
        }
        if ((int) i < currentLine) c = c.withMultipliedAlpha (0.45f);   // gia' cantate: attenuate

        g.setColour (c);
        l.glyphs.draw (g, juce::AffineTransform::translation ((float) textArea.getX(), y));
    }
}

void PrompterView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    nudgeLines (-w.deltaY * 3.0f);
}

//==============================================================================
// PrompterEditor
//==============================================================================
PrompterEditor::PrompterEditor()
{
    heading.setFont (juce::FontOptions().withHeight (20.0f).withStyle ("Bold"));
    heading.setColour (juce::Label::textColourId, theme::text);
    addAndMakeVisible (heading);

    help.setFont (juce::FontOptions().withHeight (15.0f));
    help.setColour (juce::Label::textColourId, theme::textDim);
    help.setText ("SINCRONIZZARE: 1) clicca all'inizio del primo verso  2) premi PLAY qui sotto (o F5)  "
                  "3) ogni volta che il cantante attacca un verso premi INSERISCI TEMPO (o F2, o Ctrl+T): "
                  "il tempo viene scritto e il cursore scende al verso dopo  4) SALVA.  "
                  "[Ritornello] = sezione, # nota = nota di regia.",
                  juce::dontSendNotification);
    help.setJustificationType (juce::Justification::topLeft);
    help.setMinimumHorizontalScale (1.0f);   // va a capo invece di stringere il testo
    addAndMakeVisible (help);

    editor.setMultiLine (true, true);
    editor.setReturnKeyStartsNewLine (true);
    editor.setTabKeyUsedAsCharacter (false);
    editor.setScrollbarsShown (true);
    editor.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 20.0f, juce::Font::plain));
    editor.setColour (juce::TextEditor::backgroundColourId, theme::screen);
    editor.setColour (juce::TextEditor::textColourId, theme::screenText);
    editor.setColour (juce::TextEditor::highlightColourId, theme::primary.withAlpha (0.35f));
    editor.setColour (juce::CaretComponent::caretColourId, theme::primary);
    addAndMakeVisible (editor);

    clock.setFont (juce::FontOptions().withHeight (22.0f).withStyle ("Bold"));
    clock.setColour (juce::Label::textColourId, theme::screenText);
    clock.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (clock);

    for (auto* b : { &saveButton, &cancelButton, &stampButton, &clearTimesButton, &sectionButton, &playButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);   // il cursore resta nell'editor
        b->setColour (juce::TextButton::buttonColourId, theme::surfaceDark);
        b->setColour (juce::TextButton::textColourOffId, theme::text);
        addAndMakeVisible (*b);
    }
    saveButton.setColour (juce::TextButton::buttonColourId, theme::primary);
    saveButton.setColour (juce::TextButton::textColourOffId, theme::screen);

    saveButton.onClick = [this] { if (onSave) onSave (editor.getText()); };
    cancelButton.onClick = [this] { if (onCancel) onCancel(); };
    stampButton.onClick = [this] { insertTimeAtCaretLine(); };
    stampButton.setColour (juce::TextButton::buttonColourId, theme::warning);
    stampButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    playButton.onClick = [this] { if (onPlayPause) onPlayPause(); editor.grabKeyboardFocus(); };
    clearTimesButton.onClick = [this] { removeAllTimes(); };
    sectionButton.onClick = [this]
    {
        editor.insertTextAtCaret ("[Ritornello]\n");
        editor.grabKeyboardFocus();
    };
}

void PrompterEditor::startEditing (const juce::String& songTitle, const juce::String& text)
{
    heading.setText ("TESTO DI: " + songTitle.toUpperCase(), juce::dontSendNotification);
    editor.setText (text, false);
    editor.setCaretPosition (0);
    editor.grabKeyboardFocus();
}

void PrompterEditor::setPlayhead (double posSec, bool playing)
{
    const auto text = (playing ? juce::String ("IN RIPRODUZIONE  ") : juce::String ("FERMO  "))
                      + formatPrompterTime (posSec);
    if (clock.getText() != text) clock.setText (text, juce::dontSendNotification);
    if (playing != lastPlaying)
    {
        lastPlaying = playing;
        playButton.setButtonText (playing ? "PAUSA (F5)" : "PLAY (F5)");
        clock.setColour (juce::Label::textColourId, playing ? theme::screenText : theme::warning);
    }
}

void PrompterEditor::insertTimeAtCaretLine()
{
    const double t = getPlayheadSeconds ? getPlayheadSeconds() : 0.0;
    auto text = editor.getText();
    const int caret = juce::jlimit (0, text.length(), editor.getCaretPosition());
    const int lineStart = text.substring (0, caret).lastIndexOfChar ('\n') + 1;
    int lineEnd = text.indexOfChar (lineStart, '\n');
    if (lineEnd < 0) lineEnd = text.length();

    double old = -1.0;
    const auto body = stripLeadingTimes (text.substring (lineStart, lineEnd), old).trimStart();
    const auto newLine = "[" + formatPrompterTime (t) + "] " + body;

    text = text.substring (0, lineStart) + newLine + text.substring (lineEnd);
    editor.setText (text, false);

    // Cursore all'inizio della riga successiva: si "batte" il tempo verso per verso.
    const int afterLine = lineStart + newLine.length();
    editor.setCaretPosition (afterLine < text.length() ? afterLine + 1 : afterLine);
    editor.grabKeyboardFocus();
}

void PrompterEditor::removeAllTimes()
{
    juce::StringArray raw;
    raw.addLines (editor.getText());
    for (auto& r : raw)
    {
        double t = -1.0;
        auto stripped = stripLeadingTimes (r, t);
        if (t >= 0.0) r = stripped.trimStart();
    }
    editor.setText (raw.joinIntoString ("\n"), false);
    editor.grabKeyboardFocus();
}

void PrompterEditor::paint (juce::Graphics& g) { g.fillAll (theme::background); }

void PrompterEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto top = area.removeFromTop (28);
    clock.setBounds (top.removeFromRight (320));
    heading.setBounds (top);
    help.setBounds (area.removeFromTop (58));
    auto buttons = area.removeFromBottom (40);
    area.removeFromBottom (8);
    editor.setBounds (area);

    saveButton.setBounds (buttons.removeFromRight (120).reduced (3));
    cancelButton.setBounds (buttons.removeFromRight (110).reduced (3));
    playButton.setBounds (buttons.removeFromLeft (120).reduced (3));
    stampButton.setBounds (buttons.removeFromLeft (190).reduced (3));
    clearTimesButton.setBounds (buttons.removeFromLeft (130).reduced (3));
    sectionButton.setBounds (buttons.removeFromLeft (120).reduced (3));
}

//==============================================================================
// Contenuto della finestra: barra comandi + lettura / modifica
//==============================================================================
class PrompterWindow::Content : public juce::Component
{
    PrompterWindow& owner;     // dichiarati per primi: inizializzati prima di view
    PrompterLook& look;

public:
    Content (PrompterWindow& w, PrompterLook& l) : owner (w), look (l), view (l)
    {
        setWantsKeyboardFocus (true);
        addAndMakeVisible (view);
        addChildComponent (editor);

        auto setup = [this] (juce::TextButton& b, std::function<void()> fn)
        {
            b.setWantsKeyboardFocus (false);
            b.setMouseClickGrabsKeyboardFocus (false);
            b.setColour (juce::TextButton::buttonColourId, theme::surface);
            b.setColour (juce::TextButton::textColourOffId, theme::textOnPanel);
            b.onClick = [this, fn = std::move (fn)] { fn(); refreshButtons(); };
            addAndMakeVisible (b);
            toolbar.push_back (&b);
        };
        setup (editButton,    [this] { owner.openEditor(); });
        setup (smallerButton, [this] { changeFont (-6.0f); });
        setup (biggerButton,  [this] { changeFont (6.0f); });
        setup (schemeButton,  [this]
        {
            look.scheme = (look.scheme + 1) % (int) getPrompterSchemes().size();
            lookChanged();
        });
        setup (mirrorButton,  [this] { look.mirror = ! look.mirror; lookChanged(); });
        setup (upperButton,   [this] { look.upperCase = ! look.upperCase; lookChanged(); });
        setup (alignButton,   [this] { look.centred = ! look.centred; lookChanged(); });
        setup (fontButton,    [this] { look.classicFont = ! look.classicFont; lookChanged(); });
        setup (scrollButton,  [this] { look.autoScroll = ! look.autoScroll; view.resetNudge(); lookChanged(); });
        setup (headerButton,  [this] { look.showHeader = ! look.showHeader; resized(); lookChanged(); });
        setup (monitorButton, [this] { owner.moveToNextDisplay(); });
        setup (fullButton,    [this] { owner.setPrompterFullScreen (! look.fullScreen); });

        editor.onSave = [this] (const juce::String& text) { owner.finishEditing (true, text); };
        editor.onCancel = [this] { owner.finishEditing (false, {}); };
        editor.getPlayheadSeconds = [this] { return owner.state.posSec; };
        editor.onPlayPause = [this] { if (owner.onTransport) owner.onTransport (TransportCommand::playPause); };

        addMouseListener (this, true);
        refreshButtons();
    }

    PrompterView view;
    PrompterEditor editor;

    void setEditing (bool e)
    {
        editor.setVisible (e);
        view.setVisible (! e);
        if (! e) grabKeyboardFocus();
        refreshButtons();
        showToolbar (toolbarShown);   // in modifica la barra resta sempre visibile
    }

    bool isEditing() const { return editor.isVisible(); }

    void setFullScreenLayout (bool fs)
    {
        fullScreen = fs;
        showToolbar (! fs);
        refreshButtons();
    }

    void tick()
    {
        view.animate();
        // A schermo intero la barra compare avvicinando il mouse al bordo
        // alto e sparisce da sola dopo ~3 s.
        if (fullScreen && toolbarShown && ! isEditing())
        {
            const bool overBar = getMouseXYRelative().y < toolbarHeight + 10 && isMouseOver (true);
            if (overBar) hideCountdown = 90;
            else if (--hideCountdown <= 0) showToolbar (false);
        }
    }

    void changeFont (float delta)
    {
        look.fontSize = juce::jlimit (20.0f, 240.0f, look.fontSize + delta);
        lookChanged();
    }

    void lookChanged()
    {
        view.resized();
        view.lookChanged();
        owner.scheduleSave();
        refreshButtons();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (fullScreen && ! toolbarShown && e.getEventRelativeTo (this).y < 40)
            showToolbar (true);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        if (toolbarShown || isEditing())
        {
            auto bar = area.withHeight (toolbarHeight).reduced (4, 4);
            const int w = bar.getWidth() / (int) toolbar.size();
            for (auto* b : toolbar)
                b->setBounds (bar.removeFromLeft (w).reduced (2, 0));
            // A schermo intero la barra si sovrappone al testo (niente salti).
            if (! fullScreen || isEditing()) area.removeFromTop (toolbarHeight);
        }
        view.setBounds (area);
        editor.setBounds (area);
    }

    void refreshButtons()
    {
        const auto& schemes = getPrompterSchemes();
        editButton.setButtonText (isEditing() ? "IN MODIFICA" : "MODIFICA (E)");
        editButton.setEnabled (! isEditing());
        smallerButton.setButtonText ("A-");
        biggerButton.setButtonText ("A+  " + juce::String ((int) look.fontSize));
        schemeButton.setButtonText (juce::String ("COLORI: ")
                                    + schemes[(size_t) juce::jlimit (0, (int) schemes.size() - 1, look.scheme)].name);
        mirrorButton.setButtonText (look.mirror ? "SPECCHIO: SI" : "SPECCHIO: NO");
        upperButton.setButtonText (look.upperCase ? "MAIUSCOLO: SI" : "MAIUSCOLO: NO");
        alignButton.setButtonText (look.centred ? "CENTRATO" : "A SINISTRA");
        fontButton.setButtonText (look.classicFont ? "CARATTERE: CLASSICO" : "CARATTERE: RETRO");
        scrollButton.setButtonText (look.autoScroll ? "SCORRE: AUTO" : "SCORRE: A MANO");
        headerButton.setButtonText (look.showHeader ? "TITOLO: SI" : "TITOLO: NO");
        monitorButton.setButtonText ("MONITOR >");
        fullButton.setButtonText (look.fullScreen ? "FINESTRA (F)" : "SCHERMO INTERO (F)");
        for (auto* b : toolbar)
            if (b != &editButton && b != &fullButton && b != &monitorButton)
                b->setEnabled (! isEditing());
    }

private:
    juce::TextButton editButton, smallerButton, biggerButton, schemeButton, mirrorButton,
                     upperButton, alignButton, fontButton, scrollButton, headerButton, monitorButton, fullButton;
    std::vector<juce::TextButton*> toolbar;
    static constexpr int toolbarHeight = 40;
    bool fullScreen = false, toolbarShown = true;
    int hideCountdown = 90;

    void showToolbar (bool show)
    {
        toolbarShown = show;
        hideCountdown = 90;
        for (auto* b : toolbar) b->setVisible (show || isEditing());
        resized();
    }
};

//==============================================================================
// PrompterWindow
//==============================================================================
PrompterWindow::PrompterWindow()
    : DocumentWindow ("Testi - Prompter", theme::background,
                      DocumentWindow::closeButton | DocumentWindow::minimiseButton)
{
    look = PrompterLook::load();
    // Barra del titolo disegnata da JUCE: si trascina su qualsiasi monitor e,
    // a schermo intero, sparisce del tutto (niente bordi sul palco).
    setUsingNativeTitleBar (false);
    setTitleBarHeight (28);
    content = new Content (*this, look);
    setContentOwned (content, false);
    setResizable (true, false);
    setResizeLimits (520, 320, 10000, 10000);
    placeInitially();
    setVisible (true);
    if (look.fullScreen)
    {
        look.fullScreen = false;
        setPrompterFullScreen (true);
    }
    restoring = false;
    content->grabKeyboardFocus();
    startTimerHz (30);
}

PrompterWindow::~PrompterWindow()
{
    stopTimer();
    look.save();
}

void PrompterWindow::placeInitially()
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    auto saved = juce::Rectangle<int>::fromString (look.windowBounds);

    // Posizione salvata ancora valida (monitor ancora collegato)?
    if (! saved.isEmpty())
        for (auto& d : displays.displays)
            if (d.userArea.intersects (saved.withSize (juce::jmin (saved.getWidth(), 200), 60)))
            {
                setBounds (saved);
                return;
            }

    // Prima volta (o monitor scollegato): se c'e' un secondo monitor vai li'.
    const juce::Displays::Display* target = displays.getPrimaryDisplay();
    for (auto& d : displays.displays)
        if (! d.isMain) { target = &d; break; }

    if (target != nullptr)
        setBounds (target->userArea.withSizeKeepingCentre (juce::jmin (1000, target->userArea.getWidth() - 40),
                                                           juce::jmin (720, target->userArea.getHeight() - 40)));
    else
        setBounds (100, 100, 1000, 720);   // nessun monitor rilevato: posizione fissa
}

void PrompterWindow::setState (const PrompterState& s)
{
    state = s;
    content->view.setState (s);
    if (content->isEditing()) content->editor.setPlayhead (s.posSec, s.playing);
}

bool PrompterWindow::stampTimeIfEditing()
{
    if (! isEditing()) return false;
    content->editor.insertTimeAtCaretLine();
    return true;
}

bool PrompterWindow::isEditing() const { return content->isEditing(); }

void PrompterWindow::openEditor()
{
    if (state.songIndex < 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "Testi",
                                                "Carica prima un brano dalla scaletta.", {}, this);
        return;
    }
    if (isEditing()) return;
    editingSongIndex = state.songIndex;
    editingSongTitle = state.title;
    content->editor.startEditing (state.title, state.lyrics);
    content->setEditing (true);
}

void PrompterWindow::finishEditing (bool save, const juce::String& text)
{
    if (save && onLyricsEdited && editingSongIndex >= 0)
        onLyricsEdited (editingSongIndex, editingSongTitle, text);
    editingSongIndex = -1;
    content->setEditing (false);
}

void PrompterWindow::closeButtonPressed()
{
    if (! isEditing())
    {
        setVisible (false);
        return;
    }
    juce::AlertWindow::showYesNoCancelBox (
        juce::MessageBoxIconType::QuestionIcon, "Testi",
        "Salvare le modifiche al testo prima di chiudere?",
        "Salva", "Non salvare", "Annulla", this,
        juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<PrompterWindow> (this)] (int r)
        {
            if (safe == nullptr || r == 0) return;    // Annulla
            if (r == 1) safe->finishEditing (true, safe->content->editor.getText());
            else        safe->finishEditing (false, {});
            safe->setVisible (false);
        }));
}

bool PrompterWindow::keyPressed (const juce::KeyPress& key)
{
    if (isEditing())
    {
        // Tasti non usati dall'editor di testo
        // F2 (sui portatili a volte Fn+F2), in alternativa Ctrl+T o Ctrl+Invio.
        if (key == juce::KeyPress::F2Key
            || key == juce::KeyPress ('t', juce::ModifierKeys::commandModifier, 0)
            || key == juce::KeyPress (juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0))
        {
            content->editor.insertTimeAtCaretLine();
            return true;
        }
        if (key == juce::KeyPress::F5Key)
        {
            if (onTransport) onTransport (TransportCommand::playPause);
            return true;
        }
        if (key == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0))
        {
            finishEditing (true, content->editor.getText());
            return true;
        }
        return false;
    }

    const auto code = key.getKeyCode();
    const bool shift = key.getModifiers().isShiftDown();
    if (key == juce::KeyPress::spaceKey)     { if (onTransport) onTransport (TransportCommand::playPause); return true; }
    if (key == juce::KeyPress::rightKey)     { if (onTransport) onTransport (TransportCommand::next); return true; }
    if (key == juce::KeyPress::leftKey)      { if (onTransport) onTransport (TransportCommand::prev); return true; }
    if (key.isKeyCode (juce::KeyPress::upKey) && shift)
    {
        look.readingLine = juce::jlimit (0.1f, 0.8f, look.readingLine - 0.05f);
        content->lookChanged();
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::downKey) && shift)
    {
        look.readingLine = juce::jlimit (0.1f, 0.8f, look.readingLine + 0.05f);
        content->lookChanged();
        return true;
    }
    if (key == juce::KeyPress::upKey)        { content->view.nudgeLines (-1.0f); return true; }
    if (key == juce::KeyPress::downKey)      { content->view.nudgeLines (1.0f); return true; }
    if (key == juce::KeyPress::pageUpKey)    { content->view.nudgeLines (-5.0f); return true; }
    if (key == juce::KeyPress::pageDownKey)  { content->view.nudgeLines (5.0f); return true; }
    if (key == juce::KeyPress::homeKey)      { content->view.resetNudge(); return true; }
    if (key == juce::KeyPress::escapeKey)    { if (look.fullScreen) setPrompterFullScreen (false); return true; }
    if (key == juce::KeyPress::F11Key || code == 'F' || code == 'f')
    {
        setPrompterFullScreen (! look.fullScreen);
        return true;
    }
    if (code == 'E' || code == 'e')          { openEditor(); return true; }
    if (code == 'M' || code == 'm')          { look.mirror = ! look.mirror; content->lookChanged(); return true; }
    if (code == '+' || code == '=')          { content->changeFont (6.0f); return true; }
    if (code == '-')                         { content->changeFont (-6.0f); return true; }
    return false;
}

juce::BorderSize<int> PrompterWindow::getBorderThickness() const
{
    return look.fullScreen ? juce::BorderSize<int>() : DocumentWindow::getBorderThickness();
}

void PrompterWindow::moved()
{
    DocumentWindow::moved();
    scheduleSave();
}

void PrompterWindow::resized()
{
    DocumentWindow::resized();
    scheduleSave();
}

void PrompterWindow::setPrompterFullScreen (bool fs)
{
    if (fs == look.fullScreen) return;
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = displays.getDisplayForRect (getBounds());

    if (fs)
    {
        normalBounds = getBounds();
        look.fullScreen = true;
        setResizable (false, false);
        setTitleBarHeight (0);
        if (display != nullptr) setBounds (display->totalArea);
        toFront (true);
    }
    else
    {
        look.fullScreen = false;
        setTitleBarHeight (28);
        setResizable (true, false);
        if (! normalBounds.isEmpty()) setBounds (normalBounds);
        else if (display != nullptr)
            setBounds (display->userArea.withSizeKeepingCentre (1000, 720)
                                        .getIntersection (display->userArea));
    }
    content->setFullScreenLayout (look.fullScreen);
    content->grabKeyboardFocus();
    scheduleSave();
}

void PrompterWindow::moveToNextDisplay()
{
    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
    if (displays.size() < 2) return;

    const auto* current = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getBounds());
    int index = 0;
    for (int i = 0; i < displays.size(); ++i)
        if (current != nullptr && displays.getReference (i).totalArea == current->totalArea) index = i;
    const auto& next = displays.getReference ((index + 1) % displays.size());

    auto fitIn = [&next] (juce::Rectangle<int> r)
    {
        auto ua = next.userArea;
        return ua.withSizeKeepingCentre (juce::jmin (r.getWidth(), ua.getWidth()),
                                         juce::jmin (r.getHeight(), ua.getHeight()));
    };

    if (look.fullScreen)
    {
        normalBounds = fitIn (normalBounds.isEmpty() ? juce::Rectangle<int> (1000, 720) : normalBounds);
        setBounds (next.totalArea);
    }
    else
        setBounds (fitIn (getBounds()));
    scheduleSave();
}

void PrompterWindow::scheduleSave()
{
    if (restoring) return;
    look.windowBounds = (look.fullScreen ? normalBounds : getBounds()).toString();
    saveCountdown = 30;   // ~1 s dopo l'ultimo cambiamento
}

void PrompterWindow::timerCallback()
{
    if (isVisible()) content->tick();
    if (saveCountdown > 0 && --saveCountdown == 0)
        look.save();
}
}
