#include "helper_terminal.hpp"
#include <QFontDatabase>
#include <QScrollBar>
#include <QTextBlock>

namespace lens {
HelperTerminal::HelperTerminal(QWidget *parent):QPlainTextEdit(parent) {
    setObjectName("helperTerminal");
    setAccessibleName("Admin helper installation terminal");
    setReadOnly(true);
    setAcceptDrops(false);
    setUndoRedoEnabled(false);
    setMaximumBlockCount(500);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setMinimumHeight(120);
    setCenterOnScroll(false);
    child.setWorkingDirectory("/");
    child.setProcessChannelMode(QProcess::MergedChannels);
    idle.setSingleShot(true);
    connect(&idle,&QTimer::timeout,this,[this]{
        if (!active || !beforeConfirmation || prompt!=Prompt::None) return;
        prompt=Prompt::Other;
        promptChanged(prompt);
    });
    connect(&child,&QProcess::readyReadStandardOutput,this,&HelperTerminal::drain);
    connect(&child,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status) {
        finish(status==QProcess::NormalExit?code:-1);
    });
    connect(&child,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error) {
        if (error==QProcess::FailedToStart) finish(-1);
    });
}

void HelperTerminal::start(const std::function<void(QProcess &,const QStringList &)> &launch,
                           const QStringList &arguments,bool expectsConfirmation) {
    if (active) return;
    clear();
    decode.resetState();
    line.clear();
    mode=Text;
    carriage=false;
    prompt=Prompt::None;
    beforeConfirmation=expectsConfirmation;
    active=true;
    launch(child,arguments);
}

// PTYs send CRLF, in-place progress updates and sometimes split UTF-8 or
// control sequences across reads. Retain plain, bounded lines only.
void HelperTerminal::appendOutput(QStringView text) {
    if (text.isEmpty()) return;
    auto scroll=verticalScrollBar();
    const bool follow=scroll->value()==scroll->maximum();
    QString replacement;
    for (QChar ch:text) {
        // DNF and systemd also send progress/title sequences (OSC/DCS).
        // Drop the complete sequence even when split across reads.
        if (mode==ControlString || mode==StringEscape) {
            if (ch==QChar(7) || (mode==StringEscape && ch=='\\')) mode=Text;
            else mode=ch==QChar(27)?StringEscape:ControlString;
            continue;
        }
        if (mode==Escape) {
            mode=ch=='['?Control:ch==']' || ch=='P'?ControlString:Text;
            continue;
        }
        if (mode==Control) {
            if (ch>='@' && ch<='~') mode=Text;
            continue;
        }
        if (ch==QChar(27)) {mode=Escape;continue;}
        if (ch=='\r') {carriage=true;continue;}
        if (ch=='\n') {
            replacement+=line+'\n';
            line.clear();
        } else {
            if (carriage) line.clear();
            if (ch=='\b') line.chop(1);
            else if ((ch=='\t' || ch.isPrint() || ch.isSurrogate()) && line.size()<4096) line+=ch;
        }
        carriage=false;
    }
    auto cursor=QTextCursor(document()->lastBlock());
    cursor.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
    cursor.insertText(replacement+line);
    if (follow) scroll->setValue(scroll->maximum());
}

void HelperTerminal::drain() {
    const bool first=document()->isEmpty();
    appendOutput(QString(decode(child.readAllStandardOutput())));
    idle.stop();
    if (active && prompt==Prompt::Ended) return;
    auto tail=QStringView(line).trimmed();
    const bool looksLikePrompt=tail.endsWith(u':') || tail.endsWith(u'?') || tail.endsWith(u'>');
    // DNF5 ends the prompt with a colon. pacman ends at the bracket.
    if (tail.endsWith(u':')) tail=tail.chopped(1).trimmed();
    const auto next=active && tail.endsWith(u"[y/n]",Qt::CaseInsensitive)?Prompt::Confirm:Prompt::None;
    if (prompt!=next || (first && active && !document()->isEmpty())) {
        prompt=next;
        promptChanged(prompt);
    }
    // Let a split question finish. A long pause after output can also mean
    // an unfamiliar prompt. Never send an answer or stop a process on a timer.
    if (active && beforeConfirmation && prompt==Prompt::None && !document()->isEmpty())
        idle.start(looksLikePrompt?120:15000);
}

void HelperTerminal::answer(bool yes) {
    if (!active || prompt!=Prompt::Confirm || child.state()!=QProcess::Running) return;
    // Echo is disabled by script. Display only the one explicit response.
    if (child.write(yes?"y\n":"n\n",2)!=2) return;
    beforeConfirmation=false;
    prompt=Prompt::None;
    appendOutput(yes?u"y\n":u"n\n");
    promptChanged(prompt);
}

void HelperTerminal::endInput() {
    if (!active || prompt!=Prompt::Other || child.state()!=QProcess::Running) return;
    prompt=Prompt::Ended;
    child.closeWriteChannel();
    promptChanged(prompt);
}

void HelperTerminal::finish(int code) {
    if (!active) return;
    active=false;
    drain();
    completed(code);
}
}
