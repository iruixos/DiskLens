#pragma once
#include <QPlainTextEdit>
#include <QProcess>
#include <QStringDecoder>
#include <QTimer>
#include <functional>

namespace lens {
// A single package transaction. No shell prompt, editable input, password
// handling, terminal escape actions or transcript files.
class HelperTerminal final: public QPlainTextEdit {
public:
    enum class Prompt { None, Confirm, Other, Ended };
private:
    QProcess child;
    QStringDecoder decode{QStringDecoder::Utf8};
    QString line;
    enum {Text, Escape, Control, ControlString, StringEscape} mode=Text;
    QTimer idle;
    Prompt prompt=Prompt::None;
    bool carriage=false, active=false, beforeConfirmation=false;
    void appendOutput(QStringView text);
    void drain();
    void finish(int code);
public:
    explicit HelperTerminal(QWidget *parent);
    bool running() const {return active;}
    void start(const std::function<void(QProcess &,const QStringList &)> &launch,const QStringList &arguments,
               bool expectsConfirmation);
    void answer(bool yes);
    void endInput();
    std::function<void(Prompt)> promptChanged;
    std::function<void(int)> completed;
};
}
