#pragma once
#include "common.h"
#include <functional>
#include "core/task/TaskQueue.h"
#include "FileOps.h"

/// @brief What the window of a job shows now.
enum class JobKind : u8
{
    None,       // between two dialogs: the window keeps what it shows
    Confirm,    // a question with two buttons
    Choice,     // a question with a list of answers
    Text,       // the keyboard
    Alert,      // a message with OK
    Progress,   // a bar, with a stop key when it can stop
    Usb         // the DSpico USB mode, until the console is switched off
};

enum class AlertKind : u8 { Info, Done, Warning, Error };

/// @brief What a job asks the launcher's window to show. The job thread writes it, the main thread
///        reads it; the kind goes last and the generation counts the dialogs.
struct JobDialog
{
    volatile JobKind kind = JobKind::None;
    volatile u32 generation = 0;
    char title[64] = "";
    char text[256] = "";
    char yes[24] = "";
    char no[24] = "";
    bool danger = false;
    AlertKind alert = AlertKind::Info;
    char labels[8][80];
    int labelCount = 0;
    int initial = 0;
    /// @brief The text being typed: the window edits it, the job reads it when the answer is yes.
    char edit[256] = "";
    int editMax = 0;
    // the progress
    char operation[48] = "";
    char name[96] = "";
    volatile u32 done = 0;
    volatile u32 total = 0;
    volatile int item = 0;
    volatile int items = 0;
    bool cancellable = false;
    volatile bool cancelRequested = false;
};

/// @brief One job of the launcher's own windows: a file action of SELECT's menu, or a tool for the
///        card in the GBA slot. It runs on a thread of its own, so the screen goes on drawing and
///        moving; whatever it needs to ask comes up as a window of the main screen, and the job
///        waits for the answer. This is all that is left of the stand-alone Longge DS dialogs.
class FileJob : public IFileProgress
{
public:
    FileJob();
    ~FileJob() override;

    // ---- main thread

    /// @brief Runs the body on the job thread. The window opens at once with a "please wait".
    void Start(std::function<void(FileJob&)> body);

    bool IsActive() const { return _active; }
    const JobDialog& GetDialog() const { return _dialog; }

    /// @brief Answers the dialog: 1 yes / 0 no for a question and for the keyboard, the index (-1
    ///        for none) for a list, anything for a message.
    void Answer(int value);
    void RequestCancel() { _dialog.cancelRequested = true; }
    /// @brief The text the keyboard window ended with, before it answers yes.
    void SetEditText(const char* text);

    /// @brief Call every frame. True once, on the frame the body is over (the thread is gone then).
    bool Update();

    /// @brief Set by the body: the folder shown should be read again / the GBA mode should start.
    bool TakeRefresh() { bool r = _refresh; _refresh = false; return r; }
    bool TakeLaunch() { bool r = _launch; _launch = false; return r; }

    // ---- job thread

    /// @brief A question. True for the first button.
    bool Confirm(const char* title, const char* detail, const char* yes, const char* no, bool danger = false);

    /// @brief A question with answers; the index picked, -1 for cancel.
    int Choose(const char* title, const char* detail, const char* const* labels, int count, int initial = 0);

    /// @brief The keyboard, with text as it starts. False when cancelled.
    bool EditText(const char* title, char* text, int size);

    /// @brief A message; returns when it is dismissed.
    void Alert(const char* title, const char* detail, AlertKind kind);

    /// @brief Shows the progress window (the bar starts empty); cancellable lets B stop it.
    void SetOperation(const char* operation, bool cancellable);

    /// @brief A window with no bar: something that takes a moment.
    void Busy(const char* text, const char* detail = "");

    /// @brief Waits for the answer to a Usb window, which never ends but by switching off.
    void ShowUsb(const char* title);

    bool Progress(const char* name, u32 done, u32 total, int item, int items) override;
    FileConflict Conflict(const char* targetPath, bool isDir) override;

    void RefreshFolder() { _refresh = true; }
    void StartGba() { _launch = true; }
    int Skipped() const { return _skipped; }

    /// @brief What a file result says.
    static const char* ResultText(FileResult result);

private:
    JobDialog _dialog;
    volatile bool _active = false;
    volatile bool _finished = false;
    volatile bool _refresh = false;
    volatile bool _launch = false;
    volatile bool _answered = false;
    volatile int _answer = 0;
    int _conflictAll = 0; // 0 ask, 1 overwrite all, 2 skip all
    int _skipped = 0;
    rtos_event_t _answerEvent;
    std::function<void(FileJob&)> _body;
    TaskQueue<2, sizeof(TaskBase) + 32> _queue;
    u32 _stack[16384 / 4];

    int Publish(JobKind kind);
    void Copy(char* dst, int size, const char* src);
};

/// @brief "512 B", "3.2 K", "16.0 M".
void gbaFormatSize(char* dst, int size, u32 bytes);
