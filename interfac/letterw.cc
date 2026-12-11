/*
 * NoCarrierMail offline mail reader
 * message display

 Copyright 1996 Kolossvary Tamas <thomas@tvnet.hu>
 Copyright 1997 John Zero <john@graphisoft.hu>
 Copyright 1997-2021 William McBrine <wmcbrine@gmail.com>
 Distributed under the GNU General Public License, version 3 or later. */

#include "interfac.h"
#include "../mmail/u8text.h"

LetterWindow::Line::Line()
{
    next = 0;
    text = 0;
    attr = Normal;
}

void LetterWindow::Line::out(FILE *fd)
{
    for (unsigned i = 0; i < length; i++)
         fputc(text[i], fd);
    fputc('\n', fd);
}

LetterWindow::LetterWindow()
{
    linelist = 0;
    NM.isSet = hidden = rot13 = chainUtf8 = false;
    NumOfLines = 0;
    tagline1[0] = '\0';
    To = 0;
}

LetterWindow::~LetterWindow()
{
    delete[] To;
}

net_address &LetterWindow::PickNetAddr()
{
    Line *line;
    static net_address result;
    int i;

    for (i = 0; i < NumOfLines; i++)
        if (Origin == linelist[i]->attr)
            break;

    if (i != NumOfLines) {
        line = linelist[i];
        i = line->length;

        char *end = (char *) (line->text) + i;

        while (((line->text[i - 1]) != '(') && i > 0)
            i--;
        // we have the opening bracket

        while ((i < (int) line->length) &&
              ((line->text[i] < '0') || (line->text[i] > '9')))
            i++;
        // we have the begining of the address

        char c = *end;
        *end = '\0';

        result = &line->text[i];

        *end = c;
    } else
        result = mm.letterList->getNetAddr();

    return result;
}

void LetterWindow::ReDraw()
{
    headbar->wtouch();
    header->wtouch();
    text->wtouch();
    statbar->cursor_on();  // to get it out of the way
    statbar->wtouch();
    statbar->cursor_off();
}

void LetterWindow::DestroyChain()
{
    if (linelist) {
        while (NumOfLines)
            delete linelist[--NumOfLines];
        delete[] linelist;
        linelist = 0;
    }
    letter_in_chain = -1;
}

static void rotate(unsigned char &ch)
{
    if (ch >= 'A' && ch <= 'Z')
        ch = (ch - 'A' + 13) % 26 + 'A';
    else if (ch >= 'a' && ch <= 'z')
        ch = (ch - 'a' + 13) % 26 + 'a';
}

static bool seen(const char *src)
{
    return !strncmp(src, "SEEN-BY:", 8);
}

static void skip_hidden(char *&src, bool skipSeenBy)
{
    while ((*src == 1 && !mm.synchro) || (skipSeenBy && seen(src))) {
        do
            src++;
        while (*src && (*src != '\n'));
        while (*src == '\n')
            src++;
    }
}

void LetterWindow::Line::end_line(bool inet, bool &insig, bool &skipSeenBy)
{
    // Check for sigs:

    if (inet && !insig && (text[0] == '-') && (text[1] == '-') &&
        (((text[2] == ' ') && (length == 3)) || (length == 2)))

        insig = true;

    if (insig)
        attr = Sigline;

    // Strip any trailing spaces (2):

    while (length && ((text[length - 1] == ' ') || (text[length - 1] == '\t')))
        length--;

    // Check for taglines, tearlines, and origin lines:

    if (!inet && (Normal == attr)) {
        char ch = *text;

        if ((text[1] == ch) && (text[2] == ch) &&
           ((text[3] == ' ') || (length == 3)))

            switch (ch) {
            case '.':
                if (length > 4)
                    attr = Tagline;
                break;
            case '-':
            case '~':
                attr = Tearline;
            }
        else
            if (!strncmp(text, " * Origin:", 10))
                attr = Origin;

        // SEEN-BY: should only appear after Origin:
        if (Origin == attr)
            skipSeenBy = true;
    }
}

/* Take a message as returned by getBody() -- the whole thing as one C
   string, with paragraphs separated by '\n' -- and turn it into a linked
   list with an array index, wrapping long paragraphs if needed. Also
   flags hidden and quoted lines.
*/
void LetterWindow::MakeChain(int columns, bool rejoin, bool screen)
{
    const int TABWIDTH = 8;

    int x, orgarea = -1;
    if (mm.areaList->isCollection() && !mm.areaList->isReplyArea()) {
        orgarea = mm.areaList->getAreaNo();
        mm.areaList->gotoArea(mm.letterList->getAreaID());
    }
    bool inet = !(!(mm.areaList->getType() & INTERNET));

    // Pipe color codes are a BBS thing; the user's own replies keep theirs,
    // since splitting one writes this chain back out.
    bool pipes = !inet && !mm.areaList->isReplyArea();

    DestroyChain();

    letter_in_chain = mm.letterList->getCurrent();

    bool qpenc = mm.letterList->isQP();
    if (hidden)
        mm.letterList->setQP(false);

    letter_body *msgBody = mm.letterList->getBody();

    if (hidden)
        mm.letterList->setQP(qpenc);

    Line head, *curr = &head;
    bool insig = false, skipSeenBy = false;

    /* A UTF-8 body stays UTF-8 only on its way to a UTF-8 screen. Quoting
       and saving want the single-byte text the rest of the program uses, as
       does any other console, so there it is folded to Latin-1. */
    bool u8body = mm.letterList->isUtf8();
    chainUtf8 = screen && letterUtf8();

    while (msgBody) {
#ifdef BOGUS_WARNING
        char *src = 0;
#else
        char *src;
#endif

        bool wrapped = false;
        bool end = false, allHidden = msgBody->isHidden();

        if (!hidden && allHidden)
            end = true;
        else {
            src = msgBody->getText();
            if (!u8body)
                letterconv_in(src);
            else
                if (!chainUtf8)
                    latinconv_in(u8toLatin1(src));
        }

        while (!end) {
            if (!hidden)  // skip ^A lines
                skip_hidden(src, skipSeenBy);

            if (*src) {
                curr->next = new Line;
                curr = curr->next;
                lineattr tmpattr = allHidden ? Hidden : Normal;

                NumOfLines++;

                if (*src == 1 && !mm.synchro) {  // ^A is hidden line marker
                    src++;
                    tmpattr = Hidden;
                } else
                    if (skipSeenBy && seen(src))
                        tmpattr = Hidden;

                char *dest, *begin = 0;
                curr->text = dest = src;
                int len = 0, cols = 0;   // bytes, and columns they fill
                bool full = false;

                int maxcol = columns;

                while (!end && ((cols < maxcol) || (rejoin &&
                      (Quoted == tmpattr) && (cols < 80)))) {

                    unsigned char each = *src;

                    if (each == '\n') {
                        if (wrapped) {
                            wrapped = false;

                            // Strip any trailing spaces (1):

                            while (len && (dest[-1] == ' ')) {
                                len--;
                                cols--;
                                dest--;
                            }

                            // If the next character indicates a new
                            // paragraph, quote or hidden line, this
                            // is the end of the line; otherwise make
                            // it a space:

                            each = src[1];
                            if (!each || (each == '\n') || (each == ' ')
                                || (each == '\t') || (each == '>')
                                || (each == 1) || skipSeenBy) {

                                src++;
                                break;
                            } else
                                if (!len)
                                    src++;
                                else
                                    each = ' ';
                        } else {  // if wrapped is false, EOL
                            src++;
                            break;
                        }
                    }

                    switch (each) {
                    case '\t':
                        maxcol -= (TABWIDTH - (cols % TABWIDTH));
                    case ' ':
                        // begin == start of last word (for wrapping):

                        begin = 0;
                        if (Normal == tmpattr)
                            if (cols >= (maxcol - 1))
                                wrapped = true;
                        break;
                    case '>':  // Quoted line
                        if ((cols < 5) && (Normal == tmpattr))
                            tmpattr = Quoted;
                        break;
                    case ':':
                        if ((src[1] == '-') || (src[1] == ')') ||
                            (src[1] == '('))

                            break;
                    case '|':
                        // Renegade/Telegard pipe color code, |00 to |23
                        if (pipes && (each == '|')
                            && isdigit((unsigned char) src[1])
                            && isdigit((unsigned char) src[2])
                            && ((src[1] - '0') * 10 + (src[2] - '0') < 24)) {
                            src += 3;
                            continue;
                        }
                        if ((len == 0) && (Normal == tmpattr))
                            tmpattr = Quoted;
                        break;
                    case 1:
                        if (mm.synchro) {
                            src += 2;
                            continue;
                        }
                        break;
                    default:
                        if (rot13)
                            rotate(each);
                    }

                    if ((each != ' ') && (each != '\t') && !begin)
                        begin = dest;

                    if (each) {
                        int n = 1, w = 1;

                        // A UTF-8 character, with any marks combining
                        // with it, moves as one; a wide one that would
                        // only half fit starts the next line instead.
                        if (chainUtf8) {
                            n = u8char(src, -1, &w);
                            if (cols && (cols + w > maxcol)) {
                                full = true;
                                break;
                            }
                        }
                        *dest++ = each;
                        src++;
                        while (--n) {
                            *dest++ = *src++;
                            len++;
                        }
                        len++;
                        cols += w;
                    }

                    end = !each;  // a 0-terminated string
                }

                // Start a new line on a word boundary (if needed):

                // The word being cut is the last x bytes copied. If it is
                // the whole line (text with no spaces), break it instead.
                // begin points into the copied text, not src, because src
                // skips the color codes it strips.
                int wordcols = 0;
                if (begin) {
                    x = dest - begin;
                    wordcols = (chainUtf8 && (x < len)) ?
                               u8width(dest - x, x, true) : x;
                }

                if ((full || (cols >= maxcol)) && begin && (wordcols < maxcol)
                    && (x < len) && !(rejoin && (Quoted == tmpattr))) {

                    len -= x;
                    cols -= wordcols;
                    while (x--)
                        *--src = *--dest;
                    wrapped = (Hidden != tmpattr);
                }

                curr->length = len;
                curr->attr = tmpattr;

                curr->end_line(inet, insig, skipSeenBy);

            } else
                end = true;
        }

        msgBody = msgBody->next;
    }

    linelist = new Line *[NumOfLines];
    curr = head.next;
    x = 0;
    while (curr) {
        linelist[x++] = curr;
        curr = curr->next;
    }

    if (orgarea != -1)
        mm.areaList->gotoArea(orgarea);
}

void LetterWindow::StatToggle(int mask)
{
    int stat = mm.letterList->getStatus();
    stat ^= mask;
    mm.letterList->setStatus(stat);
    ui.setAnyRead();
    DrawFlags();
}

void LetterWindow::MakeChainFixPos()
{
    MakeChain(COLS);
    if (position >= NumOfLines)
        position = (NumOfLines > y) ? NumOfLines - y : 0;
}

void LetterWindow::Draw(bool redo)
{
    if (redo) {
        rot13 = false;
        position = 0;
        tagline1[0] = '\0';
        if (!ui.dontRead()) {
            if (!mm.letterList->getRead()) {
                mm.letterList->setRead();  // nem ide kene? de.
                ui.setAnyRead();
            }
            if (mm.res.getInt(BeepOnPers) && mm.letterList->isPersonal())
                beep();
        }
    }

    if (letter_in_chain != mm.letterList->getCurrent())
        MakeChainFixPos();

    DrawHeader();
    DrawBody();
    DrawStat();
}

/* Append the net address to a string already built in the caller's buffer.
   "room" is what is left there, including the terminator: the callers fill most
   of the buffer first, and an internet address out of a packet has no length
   limit of its own. Both wrappers cost 3 characters plus the terminator. */

char *LetterWindow::netAdd(char *tmp, size_t room)
{
    net_address &na = mm.letterList->getNetAddr();
    if (na.isSet) {
        const char *p = na;
        if (*p && (room > 4))
            tmp += sprintf(tmp, (na.isInternet ? " <%.*s>" : " @ %.*s"),
                           (int) (room - 4), p);
    }
    return tmp;
}

/* Copy a header field into tmp (size bytes), at most maxcols columns of it,
   and return the end. A UTF-8 field is cut by columns without splitting a
   character. */

static char *fieldcpy(char *tmp, int size, const char *s, int maxcols,
                      bool u8)
{
    if (!u8)
        return strnzcpy(tmp, s, maxcols);

    int n = u8fit(s, -1, maxcols, size - 1, true);

    memcpy(tmp, s, n);
    tmp[n] = '\0';
    return tmp + n;
}

// Draw a header field built by fieldcpy(); returns the columns it took.
int LetterWindow::putField(int row, char *tmp, bool u8)
{
#ifdef MM_UTF8_OUT
    if (u8)
        return header->putu8(row, 8, tmp, strlen(tmp));
#else
    (void) u8;
#endif
    letterconv_in(tmp);
    return header->put(row, 8, tmp);
}

#define flagattr(x) header->attrib((x) ? C_LHFLAGSHI : C_LHFLAGS)

void LetterWindow::DrawFlags()
{
    int stat = mm.letterList->getStatus();

    flagattr(mm.letterList->getPrivate());
    header->put(2, COLS - 27, "Pvt ");
    flagattr(stat & MS_READ);
    header->put(2, COLS - 23, "Read ");
    flagattr(stat & MS_REPLIED);
    header->put(2, COLS - 18, "Repl ");
    flagattr(stat & MS_MARKED);
    header->put(2, COLS - 13, "Mark ");
    flagattr(stat & MS_SAVED);
    header->put(2, COLS - 8, "Save  ");

    header->delay_update();
}

void LetterWindow::lineCount()
{
    char tmp[40];
    int percent = ((position + y) > NumOfLines) ? 100 :
                  (((long) position + y) * 100 / NumOfLines);

    header->attrib(C_LHMSGNUM);
    sprintf(tmp, "%9d/%-10d%3d%%    ", position + 1, NumOfLines, percent);
    header->put(1, COLS - 28, tmp);
    header->delay_update();
}

void LetterWindow::UpdateHeader()
{
    char tmp[256], *p;

    int orgarea = -1;
    if (mm.areaList->isCollection() && !mm.areaList->isReplyArea()) {
        orgarea = mm.areaList->getAreaNo();
        mm.areaList->gotoArea(mm.letterList->getAreaID());
    }

    int maxToFromWidth = COLS - 42;
    if (maxToFromWidth > 255)
        maxToFromWidth = 255;

    int maxSubjWidth = COLS - 9;
    if (maxSubjWidth > 255)
        maxSubjWidth = 255;

    if (orgarea != -1)
        mm.areaList->gotoArea(orgarea);

    header->attrib(C_LHMSGNUM);
    int j = sprintf(tmp, "%ld (%d of %d)", mm.letterList->getMsgNum(),
                    mm.letterList->getCurrent() + 1,
                    mm.areaList->getNoOfLetters());

    // Synchronet VOTING.DAT tallies, when the packet shipped any for this
    // message. Only the votes carried by this packet are counted.
    int up = mm.letterList->getUpVotes();
    int down = mm.letterList->getDownVotes();
    if (up || down)
        sprintf(tmp + j, "  +%d/-%d", up, down);

    header->put(0, 8, tmp);

    if (orgarea != -1)
        mm.areaList->gotoArea(mm.letterList->getAreaID());

    // UTF-8 fields are shown as they are when the screen can take them.
    bool u8 = letterUtf8();

    header->attrib(C_LHFROM);
    p = fieldcpy(tmp, sizeof tmp, u8 ? mm.letterList->getFromU8() :
                 mm.letterList->getFrom(), maxToFromWidth, u8);
    if (mm.areaList->isEmail())
        netAdd(p, sizeof tmp - (p - tmp));
    putField(1, tmp, u8);

    header->attrib(C_LHTO);
    bool u8to = false;
    if (mm.areaList->hasTo()) {
        u8to = u8;
        p = (char *) (u8 ? mm.letterList->getToU8() : mm.letterList->getTo());
        if (*p) {
            p = fieldcpy(tmp, sizeof tmp, p, maxToFromWidth, u8);
            if (mm.areaList->isReplyArea())
                if (p != tmp)
                    netAdd(p, sizeof tmp - (p - tmp));
        } else
            *tmp = '\0';        // or the From line, still in tmp, is shown
    } else
        strnzcpy(tmp, (const char *) mm.letterList->getNetAddr(),
                 maxToFromWidth);

    putField(2, tmp, u8to);

    header->attrib(C_LHSUBJ);
    fieldcpy(tmp, sizeof tmp, u8 ? mm.letterList->getSubjectU8() :
             mm.letterList->getSubject(), maxSubjWidth, u8);
    int i = putField(3, tmp, u8);
    header->clreol(3, i + 8);

    header->attrib(C_LHDATE);
    strnzcpy(tmp, mm.letterList->getDate(), 30);

    // Truncate the date to fit, if needed:
    p = tmp;
    while (p && (strlen(tmp) > 26)) {
        p = strrchr(tmp, ' ');
        if (p)
            *p = '\0';
    }

    letterconv_in(tmp);
    header->put(0, COLS - 27, tmp);

    if (orgarea != -1)
        mm.areaList->gotoArea(orgarea);

    DrawFlags();
}

void LetterWindow::DrawHeader()
{
    header->Clear(C_LHEADTEXT);

    header->put(0, 2, "Msg#:");
    header->put(0, COLS - 33, "Date:");

    header->put(1, 2, "From:");
    header->put(1, COLS - 33, "Line:");

    if (mm.areaList->hasTo())
        header->put(2, 2, "  To:");
    else
        header->put(2, 2, "Addr:");
    header->put(2, COLS - 33, "Stat: ");
    header->put(3, 2, "Subj:");

    UpdateHeader();
}

void LetterWindow::oneLine(int i)
{
    static const coltype useatt[] = {
        C_LHIDDEN, C_LORIGIN, C_LTEAR, C_LTAGLINE, C_LTAGLINE,
        C_LQTEXT, C_LTEXT
    };
    int length, z = position + i;

    if (z < NumOfLines) {
        Line *curr = linelist[z];

        text->attrib(useatt[curr->attr]);

        if (Tagline == curr->attr) {
            length = curr->length - 4;
            if (chainUtf8) {
                // kept single-byte, as on any other console
                char t[TAGLINE_LENGTH * U8COLBYTES + 1];
                int n = u8fit(&curr->text[4], length, TAGLINE_LENGTH,
                              sizeof t - 1, true);

                memcpy(t, &curr->text[4], n);
                t[n] = '\0';
                latinconv_in(u8toLatin1(t));
                strnzcpy(tagline1, t, TAGLINE_LENGTH);
            } else {
                if (length > TAGLINE_LENGTH)
                    length = TAGLINE_LENGTH;
                strnzcpy(tagline1, &curr->text[4], length);
            }
        }
#ifdef MM_UTF8_OUT
        if (chainUtf8)
            length = text->putu8(i, 0, curr->text, curr->length);
        else
#endif
            length = text->put(i, 0, curr->text, curr->length);
    } else {
        text->attrib(C_LTEXT);
        length = 0;
    }
    text->clreol(i, length);
}

void LetterWindow::DrawBody()
{
    lineCount();

    for (int i = 0; i < y; i++)
        oneLine(i);
    text->delay_update();
}

void LetterWindow::DrawStat()
{
    static const char *helpmsg = " F1 or ? - Help ";
    char format[40], *tmp = new char[COLS + 1];

    bool expert = mm.res.getInt(ExpertMode);
    const char *pn = mm.res.get(PacketName);

    int pnlen = strlen(pn);
    if (pnlen > 20)
        pnlen = 20;
    int maxw = COLS - ((expert ? 4 : 20) + pnlen);

    bool collflag = false;
    if (mm.areaList->isCollection()) {
        if (mm.areaList->isReplyArea()) {
            maxw -= 10;
            sprintf(format, " %%.*s | REPLY in: %%-*.*s%%s");
        } else {
            maxw -= 13;
            sprintf(format, " %%.*s | PERSONAL in: %%-*.*s%%s");
        }
        mm.areaList->gotoArea(mm.letterList->getAreaID());
        collflag = true;
    } else
        sprintf(format, " %%.*s | %%-*.*s%%s");

    const char *s = mm.letterList->getNewsgrps();
    sprintf(tmp, format, pnlen, pn, maxw, maxw, s ? s :
            mm.areaList->getDescription(), expert ? "" : helpmsg);
    areaconv_in(tmp);

    if (s && ((int) strlen(s) > maxw))
        memcpy(tmp + maxw + pnlen + 1, "...", 3);

    if (collflag)
        ui.areas.Select();

    statbar->cursor_on();
    statbar->put(0, 0, tmp);
    statbar->delay_update();
    statbar->cursor_off();

    delete[] tmp;
}

void LetterWindow::TimeUpdate()
{
    int mode = mm.res.getInt(ClockMode);
    char tmp[6];
    time_t now = time(0);

    if (mode && ((now - lasttime) > 59)) {
        if (1 == mode)
            strftime(tmp, 6, "%H:%M", localtime(&now));
        else {
            unsigned long elapsed = (now - starttime) / 60;
            sprintf(tmp, "%02ld:%02ld", (elapsed / 60) % 100, elapsed % 60);
        }
        headbar->put(0, COLS - 6, tmp);
        headbar->delay_update();
        lasttime = now - (now % 60) + ((2 == mode) ? (starttime % 60) : 0);
    }
}

void LetterWindow::MakeActive(bool redo)
{
    DestroyChain();

    y = LINES - 7;

    headbar = new Win(1, COLS, 0, C_LBOTTSTAT);
    header = new Win(5, COLS, 1, C_LHEADTEXT);
    text = new Win(y, COLS, 6, C_LTEXT);
    statbar = new Win(1, COLS, LINES - 1, C_LBOTTSTAT);

    char *tmp = new char[COLS + 1];
    int i = sprintf(tmp, " " MM_TOPHEADER, sysname());
    tmp[i] = '\0';

    headbar->put(0, 0, tmp);
    headbar->clreol(0, i);
    headbar->delay_update();

    delete[] tmp;

    lasttime = 0;
    TimeUpdate();

    Draw(redo);
}

bool LetterWindow::Next()
{
    if (mm.letterList->getActive() < (mm.letterList->noOfActive() - 1)) {
        ui.letters.Move(KEY_DOWN);
        mm.letterList->gotoActive(mm.letterList->getActive() + 1);
        Draw(true);
        return true;
    } else {
        ui.back();
        doupdate();
        ui.back();
        doupdate();
        ui.areas.KeyHandle('+');
    }
    return false;
}

bool LetterWindow::Previous()
{
    if (mm.letterList->getActive() > 0) {
        ui.letters.Move(KEY_UP);
        mm.letterList->gotoActive(mm.letterList->getActive() - 1);
        Draw(true);
        return true;
    } else {
        ui.back();
        doupdate();
        ui.back();
        doupdate();
        ui.areas.KeyHandle('-');
    }
    return false;
}

void LetterWindow::Move(int dir)
{
    switch (dir) {
    case MM_UP:
        if (position > 0) {
            position--;
            text->wscroll(-1);
            oneLine(0);
            text->delay_update();
            lineCount();
        }
        break;
    case MM_DOWN:
        if (position < NumOfLines - y) {
            position++;
            lineCount();
            text->wscroll(1);
            oneLine(y - 1);
            text->delay_update();
        }
        break;
    case MM_HOME:
        position = 0;
        DrawBody();
        break;
    case MM_END:
        if (NumOfLines > y) {
            position = NumOfLines - y;
            DrawBody();
        }
        break;
    case 'B':
    case MM_PPAGE:
        position -= ((y < position) ? y : position);
        DrawBody();
        break;
    case 'F':
    case MM_NPAGE:
        if (position < NumOfLines - y) {
            position += y;
            if (position > NumOfLines - y)
                position = NumOfLines - y;
            DrawBody();
        }
        break;
    }
}

void LetterWindow::NextDown()
{
    position += y;
    if (position < NumOfLines)
        DrawBody();
    else
        Next();
}

void LetterWindow::Delete()
{
    DestroyChain();
    delete headbar;
    delete header;
    delete text;
    delete statbar;
    headbar = header = text = statbar = 0;
}

bool LetterWindow::Save(int stype)
{
    FILE *fd;

    static const char *ntemplate[] = {
        "%.8s.%.03d", "%.8s.all", "%.8s.mkd"
    };

    static char keepname[3][128];
    char filename[128], oldfname[128];

    stype--;

    if (keepname[stype][0])
        strcpy(filename, keepname[stype]);
    else {
        switch (stype) {
        case 2:  // Marked
        case 1:  // All
            sprintf(filename, ntemplate[stype], mm.areaList->getName());
            break;
        case 0:  // This one
            sprintf(filename, ntemplate[0], mm.areaList->getName(),
                    mm.letterList->getCurrent());
        }

        unspace(filename);
    }

    strcpy(oldfname, filename);

    if (ui.savePrompt("Save to file:", filename)) {
        mychdir(mm.res.get(SaveDir));
        fd = fopen(homify(filename), "at");
        if (fd) {
            int num = mm.letterList->noOfActive();

            switch (stype) {
            case 2:
            case 1:
                for (int i = 0; i < num; i++) {
                    mm.letterList->gotoActive(i);
                    if ((stype == 1) ||
                        (mm.letterList->getStatus() & MS_MARKED))

                        write_to_file(fd);
                }
                break;
            case 0:
                write_to_file(fd);
            }
            fclose(fd);
            if (!stype)
                MakeChain(COLS);

            ui.setAnyRead();
        } else {
            char tmp[142];

            sprintf(tmp, "%s: Save failed", filename);
            ui.nonFatalError(tmp);

            return false;
        }
        if (strcmp(filename, oldfname))
            strcpy(keepname[stype], filename);

        return true;
    } else {
        ui.nonFatalError("Save aborted");

        return false;
    }
}

void LetterWindow::write_header_to_file(FILE *fd)
{
    enum {system, area, newsg, date, from, to, addr, subj, items};
    static const char *names[items] = {"System", "  Area", "Newsgr",
        "  Date", "  From", "    To", "  Addr", "  Subj"};
    char Header[512], *p;
    int j;

    for (j = 0; j < 72; j++)
        fputc('=', fd);
    fputc('\n', fd);

    mm.areaList->gotoArea(mm.letterList->getAreaID());

    const char *head[items] = {
        mm.packet->getBBSName(), mm.areaList->getDescription(),
        mm.letterList->getNewsgrps(), mm.letterList->getDate(),
        mm.letterList->getFrom(), mm.letterList->getTo(),
        mm.letterList->getNetAddr(), mm.letterList->getSubject()
    };

    ui.areas.Select();

    head[to + mm.areaList->hasTo()] = 0;
    if (head[newsg])
        head[area] = 0;

    for (j = 0; j < items; j++)
        if (head[j]) {
            p = strnzcpy(Header, head[j], 511);
            if (((j == from) && mm.areaList->isEmail())
                || ((j == to) && mm.areaList->isReplyArea()))

                netAdd(p, sizeof Header - (p - Header));
            letterconv_in(Header);
            fprintf(fd, " %s: %s\n", names[j], Header);
        }

    for (j = 0; j < 72; j++)
        fputc('-', fd);
    fputc('\n', fd);
}

void LetterWindow::write_to_file(FILE *fd)
{
    write_header_to_file(fd);

    // write chain to file

    MakeChain(80, false, false);
    for (int i = 0; i < NumOfLines; i++)
        linelist[i]->out(fd);
    fputc('\n', fd);

    // set saved, unmarked -- not part of writing to a file, but anyway

    int stat = mm.letterList->getStatus();
    int oldstat = stat;
    stat |= MS_SAVED;
    stat &= ~MS_MARKED;
    mm.letterList->setStatus(stat);
    if (stat != oldstat)
        ui.setAnyRead();
}

/* endwin() before the notice so it prints after curses releases the terminal
   (mysystem() sees it's already down and skips its own). A GUI program
   otherwise leaves the terminal at a bare prompt, looking hung, until its
   window is closed. */
static void externalNotice(const char *what)
{
    endwin();
    printf("NoCarrierMail: %s\n", what);
    fflush(stdout);
}

void LetterWindow::ViewExternal()
{
    const char *cmd = mm.res.get(viewer);

    if (!cmd || !*cmd) {
        ui.nonFatalError(
            "No viewer set (add a \"Viewer\" line to " RCNAME ")");
        return;
    }

    char *fname = mytmpnam();
    FILE *fd = fopen(fname, "wt");

    if (fd) {
        write_header_to_file(fd);
        for (int i = 0; i < NumOfLines; i++)
            linelist[i]->out(fd);
        fclose(fd);

        externalNotice("waiting for the external viewer to close...");
        mysystem2(cmd, fname);
        remove(fname);
        ui.redraw();
    } else
        ui.nonFatalError("Could not open a temporary file for the pager");

    delete[] fname;
}

void LetterWindow::OpenLink()
{
    const char *cmd = mm.res.get(browser);

    if (!cmd || !*cmd) {
        ui.nonFatalError(
            "No browser set (add a \"Browser\" line to " RCNAME ")");
        return;
    }

    const char *url = ui.linkMenu(mm.letterList->getBody(), hidden);

    if (url) {
        externalNotice("opening the link...");
        int result = openURL(cmd, url);
        ui.redraw();
        if (-1 == result)
            ui.nonFatalError("Could not start the browser");
    }
}

// For searches (may want to start at position == -1):
void LetterWindow::setPos(int x)
{
    position = x;
}

int LetterWindow::getPos()
{
    return position;
}

searchret LetterWindow::search(const char *item)
{
    searchret found = False;

    for (int x = position + 1; (x < NumOfLines) && (found == False); x++) {

        if (text->keypressed() == 27) {
            found = Abort;
            break;
        }

        found = searchstr(linelist[x]->text, item,
                          linelist[x]->length) ? True : False;

        if (found == True) {
            position = x;
            if (ui.active() == letter)
                DrawBody();
        }
    }

    return found;
}

void LetterWindow::KeyHandle(int key)
{
    int t_area;

    switch (key) {
    case ERR:                           // no key pressed
        if (ui.active() == letter)
            TimeUpdate();
        break;
#ifdef USE_MOUSE
    case MM_MOUSE:
        if (0 == mm_mouse_event.y)
            Move(KEY_UP);
        else
            if ((LINES - 1) == mm_mouse_event.y)
                Move(KEY_DOWN);
            else
                if (mm_mouse_event.y > 5) {
                    if (mm_mouse_event.y > (LINES >> 1))
                        NextDown();
                    else
                        Move(KEY_PPAGE);
                } else
                    if (3 == mm_mouse_event.y) {
                        if (mm_mouse_event.x >= (COLS - 8))
                            KeyHandle('S');
                        else
                            if (mm_mouse_event.x >= (COLS - 13))
                                KeyHandle('M');
                            else
                                if (mm_mouse_event.x >= (COLS - 18))
                                    KeyHandle('R');
                                else
                                    if (mm_mouse_event.x >= (COLS - 23))
                                        KeyHandle('U');
                                    else
                                        if (mm_mouse_event.x >= (COLS - 27))
                                            KeyHandle('N');
                    }
        break;
#endif
    case 'D':
        rot13 = !rot13;
        MakeChainFixPos();
        DrawBody();
        break;
    case 'X':
        hidden = !hidden;
        MakeChainFixPos();
        DrawBody();
        break;
    case 'I':
        {
            bool stripCR = mm.res.getInt(StripSoftCR);
            mm.res.set(StripSoftCR, !stripCR);
        }
        MakeChainFixPos();
        DrawBody();
        break;
    case 'S':
        Save(1);
        DrawFlags();
        ReDraw();
        break;
    case 'L':
        ViewExternal();
        break;
    case 'G':
        OpenLink();
        break;
    case '?':
    case MM_F1:
        ui.changestate(letter_help);
        break;
    case 'V':
    case 1:                             // Ctrl-A
        {
            int nextAns;
            bool cont = false;
            do {
                Delete();
                nextAns = ui.ansiLoop(mm.letterList->getBody(),
                                      mm.letterList->getSubject(),
                                      mm.letterList->isLatin());
                if (nextAns == 1)
                    cont = Next();
                else if (nextAns == -1)
                    cont = Previous();
            } while (nextAns && cont);
        }
        break;
    case MM_RIGHT:
        if (mm.res.getInt(UseLynxNav))
            break;
    case MM_PLUS:
        Next();
        break;
    case MM_LEFT:
        if (mm.res.getInt(UseLynxNav)) {
            ui.back();
            break;
        }
    case MM_MINUS:
        Previous();
        break;
    case ' ':
        NextDown();
        break;
    case 6:                             // Ctrl-F
        EditLetter(true);
        ui.redraw();
        break;
    default:
        if (mm.areaList->isReplyArea()) {
            switch(key) {
            case 'R':
            case 'E':
                if (mm.reply->isVote((int) mm.letterList->getMsgNum())) {
                    ui.nonFatalError("A vote cannot be edited");
                    break;
                }
                EditLetter(false);
                ui.redraw();
                break;
            case MM_DEL:
            case 'K':
                ui.kill_letter();
                break;
            case 2:                     // Ctrl-B
                if (mm.reply->isVote((int) mm.letterList->getMsgNum()))
                    break;
                SplitLetter();
                ui.redraw();
                break;
            default:
                Move(key);
            }
        } else {
            switch (key) {
            case '\t':
                ui.letters.Next();
                Draw(true);
                break;
            case 'M':
            case 'U':
                StatToggle((key == 'M') ? MS_MARKED : MS_READ);
                break;
            case 'R':                   // Allow re-editing from here:
            case 'O':
                if (mm.letterList->getStatus() & MS_REPLIED)
                    if (EditOriginal()) {
                        ui.redraw();
                        break;
                    }
            case 5:
            case 'E':
                t_area = ui.areaMenu();
                if (t_area != -1) {
                    mm.areaList->gotoArea(t_area);

                    if ((5 == key) || mm.areaList->isEmail()) {
                        if ((5 == key) || ('E' == key))
                            ui.addressbook();
                        else {
                            net_address nm = PickNetAddr();
                            set_Letter_Params(nm, 0);
                        }
                    }
                    EnterLetter(t_area, (5 == key) ? 'E' : key);
                }
                break;
            case 'N':
                t_area = (mm.areaList->getType() & INTERNET) ?
                         mm.areaList->findInternet() :
                         mm.areaList->findNetmail();
                if (t_area != -1) {
                    net_address nm = PickNetAddr();
                    if (nm.isSet) {
                        set_Letter_Params(nm, 0);
                        EnterLetter(t_area, 'N');
                    } else
                        ui.nonFatalError("No reply address");
                } else
                    ui.nonFatalError("Netmail is not available");
                break;
            case 'T':
                GetTagline();
                break;
            case 'W':
                VoteMenu();
                break;
            default:
                Move(key);
            }
        }
    }
}

// Cast an up/down vote on the current message (Synchronet QWK packets
// only). The vote travels to the BBS in the reply packet.
void LetterWindow::VoteMenu()
{
    static const char *voteopts[] = { "Upvote", "Downvote", "Quit" };

    const char *msgid = mm.letterList->getMsgID();
    if (!mm.synchro || !msgid || !*msgid) {
        ui.nonFatalError("Voting needs a Synchronet packet with HEADERS.DAT");
        return;
    }

    int z = ui.WarningWindow("Vote on this message?", voteopts, 3);
    if (!z)
        return;

    int orgarea = mm.areaList->getAreaNo();
    mm.areaList->gotoArea(mm.letterList->getAreaID());

    bool usealias = mm.areaList->getUseAlias();
    const char *name = usealias ? mm.packet->getAliasName() : 0;
    if (!name || !*name)
        name = mm.packet->getLoginName();

    bool ok = mm.areaList->enterVote(mm.letterList->getAreaID(), msgid,
                  name, mm.letterList->getSubject(), (2 == z));

    mm.areaList->gotoArea(orgarea);

    if (ok)
        ui.setUnsaved();
    else
        ui.nonFatalError("Could not vote (already voted in this packet?)");

    ui.redraw();
}

// ***** LinkListWindow *****

LinkListWindow::LinkListWindow() : links(0), shown(0), nlinks(0), nshown(0),
                                   chosen(-1), detail(0)
{
}

LinkListWindow::~LinkListWindow()
{
    clear();
}

void LinkListWindow::clear()
{
    while (nlinks)
        delete[] links[--nlinks];
    delete[] links;
    links = 0;
    delete[] shown;
    shown = 0;
}

// Index in links[] of the i'th row of the list.
int LinkListWindow::at(int i)
{
    return shown ? shown[i] : i;
}

void LinkListWindow::add(const char *url, long len)
{
    for (int c = 0; c < nlinks; c++)
        if (((long) strlen(links[c]) == len) && !strncmp(links[c], url, len))
            return;

    char **grown = new char *[nlinks + 1];
    for (int c = 0; c < nlinks; c++)
        grown[c] = links[c];
    delete[] links;
    links = grown;

    links[nlinks] = new char[len + 1];
    strnzcpy(links[nlinks++], url, len);
}

/* The body is the one getBody() returns, which frees the letter window's
   text; the redraw on the way into the list builds it again. Hidden lines are
   skipped by the same rule MakeChain() uses, unless they are being shown. */
int LinkListWindow::init(letter_body *body, bool showHidden)
{
    clear();
    position = active = 0;
    chosen = -1;

    for (; body; body = body->next) {
        if (body->isHidden() && !showHidden)
            continue;

        const char *t = body->getText(), *end = t + body->getLength();

        while (t < end) {
            const char *eol = (const char *) memchr(t, '\n', end - t);
            if (!eol)
                eol = end;

            if (showHidden || (1 != *t) || mm.synchro) {
                const char *u;
                long n;

                for (const char *s = t; (u = findURL(s, eol - s, &n)) != 0;
                     s = u + n)
                    add(u, n);
            }
            t = eol + 1;
        }
    }
    return nlinks;
}

/* A link too long for its row ends there in '>', and a few rows under the
   list show the highlighted one in full -- the part that is cut off is the
   part that tells two such links apart. */
void LinkListWindow::MakeActive()
{
    enum {maxdetail = 4};

    list_max_x = COLS - 10;
    top_offset = 3;

    size_t longest = 0;
    for (int c = 0; c < nlinks; c++)
        if (strlen(links[c]) > longest)
            longest = strlen(links[c]);

    int width = list_max_x - 2;
    detail = 0;
    if (longest > (size_t) (list_max_x - 1)) {
        detail = (int) ((longest + width - 1) / width);
        if (detail > maxdetail)
            detail = maxdetail;
    }

    int extra = detail ? detail + 1 : 0;
    int n = NumOfItems();

    list_max_y = (n < LINES - 10 - extra) ? n : LINES - 10 - extra;

    borderCol = C_LALBTEXT;

    list = new InfoWin(list_max_y + 4 + extra, list_max_x + 2, 3, borderCol,
                       0, C_SBACK, 4 + extra, top_offset);

    list->put(1, 2, "Open which link?");
    if (detail)
        list->horizline(top_offset + list_max_y);

    DrawAll();
}

void LinkListWindow::drawDetail(const char *url)
{
    int width = list_max_x - 2, row = top_offset + list_max_y + 1;
    size_t left = strlen(url);
    char *buf = new char[width + 1];

    list->attrib(C_LALLINES);
    for (int r = 0; r < detail; r++) {
        int take = (left > (size_t) width) ? width : (int) left;
        bool more = (r == detail - 1) && (left > (size_t) width);

        if (more)
            sprintf(buf, "%.*s...", width - 3, url);
        else
            sprintf(buf, "%-*.*s", width, take, url);
        list->put(row + r, 2, buf);

        url += take;
        left -= take;
    }
    list->delay_update();

    delete[] buf;
}

void LinkListWindow::Delete()
{
    delete list;
}

const char *LinkListWindow::getLink()
{
    return (chosen >= 0) ? links[chosen] : 0;
}

int LinkListWindow::NumOfItems()
{
    return shown ? nshown : nlinks;
}

void LinkListWindow::oneLine(int i)
{
    const char *url = links[at(position + i)];
    int room = list_max_x - 1;

    if (strlen(url) > (size_t) room)
        sprintf(list->lineBuf, " %.*s>", room - 1, url);
    else
        sprintf(list->lineBuf, " %-*s", room, url);
    DrawOne(i, C_LALLINES);

    if (detail && (position + i == active))
        drawDetail(url);
}

searchret LinkListWindow::oneSearch(int x, const char *item, int)
{
    return searchstr(links[at(x)], item) ? True : False;
}

bool LinkListWindow::extrakeys(int key)
{
    switch (key) {
    case MM_ENTER:
        chosen = (active < NumOfItems()) ? at(active) : -1;
    }
    return false;
}

void LinkListWindow::setFilter(const char *item)
{
    delete[] shown;
    shown = 0;

    if (*item) {
        shown = new int[nlinks];
        nshown = 0;
        for (int c = 0; c < nlinks; c++)
            if (searchstr(links[c], item))
                shown[nshown++] = c;

        // As the other lists do: a filter that leaves nothing is dropped.
        if (!nshown) {
            delete[] shown;
            shown = 0;
        }
    }
    position = active = 0;
}
