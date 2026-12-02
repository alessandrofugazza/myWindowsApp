#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "Helpers/buttonhelpers.h"
#include "Helpers/supabasecredential.h"
#include "Helpers/chromebridge.h"
#include "Helpers/imagematch.h"
#include "Models/studybutton.h"
#include "Data/studybuttonrepository.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QDebug>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QListWidget>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QSet>
#include <algorithm>
#include <utility>
#include <QMessageBox>
#include <QStatusBar>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QHeaderView>
#include <QComboBox>
#include <QGroupBox>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextEdit>

#include <QPlainTextEdit>
#include <QProcess>
#include <QClipboard>
#include <QThread>
#include <QBuffer>
#include <QFileDialog>
#include <QImage>
#include <QDesktopServices>
#include <QRegularExpression>
#include <QUrl>
#include <memory>
#include <QSignalBlocker>
#include <QPainter>
#include <QPaintEvent>
#include <cmath>

#define NOMINMAX
#include <windows.h>

namespace {
constexpr int kTaskIntervalMinutes = 25;

struct ChromeWindow
{
    HWND handle;
    QString title;
};

BOOL CALLBACK collectChromeWindows(HWND handle, LPARAM parameter)
{
    if (!IsWindowVisible(handle) || GetWindow(handle, GW_OWNER))
        return TRUE;
    wchar_t className[128]{};
    if (!GetClassNameW(handle, className, 128)
        || QString::fromWCharArray(className) != "Chrome_WidgetWin_1")
        return TRUE;
    DWORD processId = 0;
    GetWindowThreadProcessId(handle, &processId);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process)
        return TRUE;
    wchar_t path[32768]{};
    DWORD length = 32768;
    const bool chrome = QueryFullProcessImageNameW(process, 0, path, &length)
        && QFileInfo(QString::fromWCharArray(path, length)).fileName().compare("chrome.exe", Qt::CaseInsensitive) == 0;
    CloseHandle(process);
    if (!chrome)
        return TRUE;
    const int titleLength = GetWindowTextLengthW(handle);
    if (titleLength <= 0)
        return TRUE;
    QVector<wchar_t> title(titleLength + 1);
    const int copied = GetWindowTextW(handle, title.data(), title.size());
    if (copied > 0)
        reinterpret_cast<QList<ChromeWindow> *>(parameter)->append({handle, QString::fromWCharArray(title.data(), copied)});
    return TRUE;
}

struct ProcessWindowSearch
{
    QString exeName;
    HWND handle = nullptr;
};

BOOL CALLBACK findProcessWindow(HWND handle, LPARAM parameter)
{
    auto *search = reinterpret_cast<ProcessWindowSearch *>(parameter);
    if (!IsWindowVisible(handle) || GetWindow(handle, GW_OWNER) || IsHungAppWindow(handle))
        return TRUE;
    RECT bounds{};
    if (!GetWindowRect(handle, &bounds) || bounds.right - bounds.left < 300 || bounds.bottom - bounds.top < 300)
        return TRUE;
    DWORD processId = 0;
    GetWindowThreadProcessId(handle, &processId);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process)
        return TRUE;
    wchar_t path[32768]{};
    DWORD length = 32768;
    const bool match = QueryFullProcessImageNameW(process, 0, path, &length)
        && QFileInfo(QString::fromWCharArray(path, length)).fileName().compare(search->exeName, Qt::CaseInsensitive) == 0;
    CloseHandle(process);
    if (!match)
        return TRUE;
    search->handle = handle;
    return FALSE;
}

HWND findWindowOfProcess(const QString &exeName)
{
    ProcessWindowSearch search{exeName};
    EnumWindows(findProcessWindow, reinterpret_cast<LPARAM>(&search));
    return search.handle;
}

QImage grabWindowImage(HWND handle, QPoint *origin)
{
    RECT rect{};
    if (!GetWindowRect(handle, &rect))
        return {};
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0)
        return {};
    *origin = QPoint(rect.left, rect.top);
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage image;
    if (bitmap && bits)
    {
        HGDIOBJ previous = SelectObject(memory, bitmap);
        if (BitBlt(memory, 0, 0, width, height, screen, rect.left, rect.top, SRCCOPY | CAPTUREBLT))
            image = QImage(static_cast<const uchar *>(bits), width, height, width * 4,
                           QImage::Format_RGB32).copy();
        SelectObject(memory, previous);
    }
    if (bitmap)
        DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return image;
}

void doubleClickAt(const QPoint &position)
{
    SetCursorPos(position.x(), position.y());
    INPUT click[2]{};
    click[0].type = INPUT_MOUSE;
    click[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    click[1].type = INPUT_MOUSE;
    click[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, click, sizeof(INPUT));
    Sleep(80);
    SendInput(2, click, sizeof(INPUT));
}

void forceForeground(HWND handle)
{
    if (IsIconic(handle))
        ShowWindowAsync(handle, SW_RESTORE);
    const HWND foreground = GetForegroundWindow();
    if (foreground == handle)
        return;
    const DWORD currentThread = GetCurrentThreadId();
    const DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const bool attached = foregroundThread && foregroundThread != currentThread
        && AttachThreadInput(currentThread, foregroundThread, TRUE);
    SetWindowPos(handle, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    BringWindowToTop(handle);
    SetForegroundWindow(handle);
    if (attached)
        AttachThreadInput(currentThread, foregroundThread, FALSE);
}

class AppDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &,
                          const QModelIndex &) const override
    {
        auto *editor = new QComboBox(parent);
        editor->setAutoFillBackground(true);
        editor->addItems({"Chrome", "Kindle"});
        return editor;
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &) const override
    {
        editor->setGeometry(option.rect);
    }

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        static_cast<QComboBox *>(editor)->setCurrentText(index.data(Qt::EditRole).toString());
    }

    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override
    {
        model->setData(index, static_cast<QComboBox *>(editor)->currentText(), Qt::EditRole);
    }
};

QString credentialTarget(const QUrl &baseUrl)
{
    const QByteArray hash = QCryptographicHash::hash(baseUrl.toString().toUtf8(),
                                                      QCryptographicHash::Sha256).toHex();
    return QStringLiteral("myWindowsApp/Supabase/") + QString::fromLatin1(hash);
}

class PriorityDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &,
                          const QModelIndex &) const override
    {
        auto *editor = new QSpinBox(parent);
        editor->setRange(1, 99);
        return editor;
    }
};

class IncompleteIndicator : public QWidget
{
public:
    explicit IncompleteIndicator(QPushButton *button)
        : QWidget(button)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        button->installEventFilter(this);
        setGeometry(button->rect());
        hide();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == parentWidget() && event->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());

        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(255, 255, 255), 1.4,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        const qreal x = width() - 20.0;
        const qreal scale = qMin(1.0, height() / 32.0);

        painter.translate(x, height() / 2.0);
        painter.scale(scale, scale);

        if (parentWidget()->property("incomplete").toBool())
        {
            const QPointF center(0.0, -8.0);
            const qreal radius = 4.5;
            const QRectF arcRect(
                center.x() - radius,
                center.y() - radius,
                radius * 2.0,
                radius * 2.0
                );

            painter.drawArc(arcRect, 360, 315 * 16);
        }

        if (parentWidget()->property("hasTopicNotes").toBool())
        {
            painter.drawRoundedRect(QRectF(-4.5, 2.0, 9.0, 12.0), 1.0, 1.0);
            painter.drawLine(QPointF(-2.0, 6.0), QPointF(2.0, 6.0));
            painter.drawLine(QPointF(-2.0, 9.0), QPointF(2.0, 9.0));
        }
    }
};

void updateIncompleteIndicator(QPushButton *button, bool incomplete)
{
    auto *indicator = static_cast<IncompleteIndicator *>(
        button->findChild<QWidget *>(QStringLiteral("incompleteIndicator"),
                                     Qt::FindDirectChildrenOnly));

    const bool visible = incomplete || button->property("hasTopicNotes").toBool();

    if (!indicator && visible)
    {
        indicator = new IncompleteIndicator(button);
        indicator->setObjectName(QStringLiteral("incompleteIndicator"));
    }

    if (indicator)
    {
        indicator->setVisible(visible);
        if (visible)
        {
            indicator->raise();
            indicator->update();
        }
    }
}
}

// constructor
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    networkManager = new QNetworkAccessManager(this);
    chromeBridge = new ChromeBridge(this);

    // *****************************************************************************************************************
    // SIGNALS AND SLOTS CONNECTIONS
    // *****************************************************************************************************************

    connect(
        ui->reopenLastTopicBtn,
        &QPushButton::clicked,
        this,
        &MainWindow::onReopenLastTopicBtnClicked
        );

    connect(
        ui->studyIsDoneBtn,
        &QPushButton::clicked,
        this,
        &MainWindow::onStudyIsDoneBtnClicked
        );

    connect(
        ui->undoBtn,
        &QPushButton::clicked,
        this,
        &MainWindow::onUndoBtnClicked
        );

    connect(
        ui->resetTopicsBtn,
        &QPushButton::clicked,
        this,
        &MainWindow::onResetTopicsBtnClicked
        );

    connect(
        ui->taskIsDoneBtn,
        &QPushButton::clicked,
        this,
        &MainWindow::onTaskIsDoneBtnClicked
        );

    connect(ui->debugBtn,
            &QPushButton::clicked,
            this,
            [this]()
            {
                if (taskIsTriggered)
                    return;

                qDebug() << "fixed minutes for task chance:" << kTaskIntervalMinutes;

                chanceStartTime =
                    QDateTime::currentDateTime().addSecs(
                        -(kTaskIntervalMinutes * 60)
                        );

                doTaskTriggeredStuff();

            }
            );

    connect(
        ui->topicNotesEdit,
        &QPlainTextEdit::textChanged,
        this,
        &MainWindow::saveTopicNotes
        );

    connect(
        ui->markIncompleteBtn,
        &QPushButton::clicked,
        this,
        &MainWindow::toggleTopicIncomplete
        );

    connect(
        ui->incompleteTopicsList,
        &QListWidget::itemDoubleClicked,
        this,
        [this](QListWidgetItem *item)
        {
            QPushButton *btn =
                findChild<QPushButton*>(item->data(Qt::UserRole).toString());

            if (btn != nullptr &&
                btn->property("trackedColorButton").toBool())
            {
                handleStudyButtonClicked(btn);
            }
        }
        );

    // *****************************************************************************************************************
    // HOTKEYS REGISTRATION
    // *****************************************************************************************************************

    HWND hwnd = reinterpret_cast<HWND>(winId());

    if (!RegisterHotKey(hwnd, FINISH_HOTKEY_ID, MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'D')
        )
    {
        qDebug() << "RegisterHotKey for Shift + Alt + D failed. Error:" << GetLastError();
    }
    // else
    // {
    //     qDebug() << "RegisterHotKey for Shift + Alt + D succeeded";
    // }



    // *****************************************************************************************************************
    // INITIAL UI STATE
    // *****************************************************************************************************************

    //Shows the production view first.
    ui->viewsStack->setCurrentWidget(ui->productionView);

    // Sets temporary label text before settings are loaded.
    // CHECK do this for other settings?
    ui->currentChanceLbl->setText("settings not read yet");

    setupStudyButtons();

    // CHECK why here and not before? right after setup
    readSettings();

    const QString savedNotesTopic = QSettings().value("selectedNotesTopic").toString();
    restoreStudyButtonSettings();
    QPushButton *savedNotesButton = findChild<QPushButton *>(savedNotesTopic);
    if (!savedNotesTopic.isEmpty() && savedNotesButton
        && savedNotesButton->property("trackedColorButton").toBool())
        loadTopicNotes(savedNotesTopic);

    restoreIncompleteTopics();
    setupCloudSyncControls();
    setupTopicDetailsView();



    // *****************************************************************************************************************
    // SETTINGS LOGIC
    // *****************************************************************************************************************

    // setting that determins timespan for buttons
    connect(
        ui->btnColorTimeSpanSpinbox,
        QOverload<int>::of(&QSpinBox::valueChanged),
        this,
        [this](int)
        {
            QList<QPushButton*> buttons = findChildren<QPushButton*>();

            for (QPushButton *btn : std::as_const(buttons))
            {
                if (!btn->property("trackedColorButton").toBool())
                    continue;

                // CHECK why are these two being run here?
                updateButtonColor(
                    btn,
                    buttonColorReferenceTime(btn)
                    );
    connect(ui->casualModeCb, &QCheckBox::toggled, this, [this](bool) { writeSettings(); });
            }

            // CHECK why writing entire settings everytime instead of updating just the single value?
            writeSettings();
        }
        );


    // *****************************************************************************************************************
    // TRAY ICON
    // *****************************************************************************************************************

    // trayIcon = new QSystemTrayIcon(this);
    // trayIcon->setIcon(QIcon(":/qt-project.org/windows/cursors/images/openhandcursor_32.png"));
    // trayIcon->setIcon(QIcon(":/icons/favicon.ico"));
    // trayIcon->setToolTip("My Windows App");
    // trayIcon->show();

    QIcon icon(":/icons/rsc/img/favicon.ico");

    // qDebug() << "isNull:" << icon.isNull();

    trayIcon = new QSystemTrayIcon(this);
    trayIcon->setIcon(icon);
    trayIcon->setToolTip("My Windows App");
    trayIcon->show();

    connect(
        trayIcon,
        &QSystemTrayIcon::activated,
        this,
        &MainWindow::trayIconActivated
        );

    // *****************************************************************************************************************
    // NAVIGATION
    // *****************************************************************************************************************

    connect(
        ui->actionOtherView,
        &QAction::triggered,
        this,
        [this]()
        {
            ui->viewsStack->setCurrentWidget(ui->otherView);
        }
        );

    connect(
        ui->actionProductionView,
        &QAction::triggered,
        this,
        [this]()
        {
            ui->viewsStack->setCurrentWidget(ui->productionView);
        }
        );

    connect(
        ui->actionEdit_Options,
        &QAction::triggered,
        this,
        [this]()
        {
            ui->viewsStack->setCurrentWidget(ui->optionsView);
        }
        );

    // set up cursor pointer for all buttons

    QList<QPushButton*> allButtons = findChildren<QPushButton*>();

    for (QPushButton *btn : allButtons)
    {
        btn->setCursor(Qt::PointingHandCursor);
    }

    // Check the elapsed time every second, even when the window is not active.
    // The task triggers once 25 minutes have passed since chanceStartTime.
    QTimer *taskTimer = new QTimer(this);
    connect(taskTimer, &QTimer::timeout, this, [this]()
            {
                ui->studyIsDoneBtn->setEnabled(getSelectedStudyButton() != nullptr);
                if (!getSelectedStudyButton() && !currentNotesTopic.isEmpty())
                {
                    saveTopicNotes();
                    currentNotesTopic.clear();
                    QSettings().setValue("selectedNotesTopic", QString());
                    const QSignalBlocker notesBlocker(ui->topicNotesEdit);
                    ui->topicNotesEdit->clear();
                    ui->topicNotesEdit->setEnabled(false);
                    ui->topicNotesLbl->setText("No topic selected");
                }
                checkTaskWithChance();
            });
    taskTimer->start(1000);
    ui->studyIsDoneBtn->setEnabled(false);
    QTimer::singleShot(0, this, [this]() { syncTopicsWithSupabase(false, true); });
}

// *****************************************************************************************************************
// DESTRUCTOR
// *****************************************************************************************************************

MainWindow::~MainWindow()
{
    HWND hwnd = reinterpret_cast<HWND>(winId());

    UnregisterHotKey(
        hwnd,
        FINISH_HOTKEY_ID
        );


    delete ui;
}

// *****************************************************************************************************************
// FUNCTIONS
// *****************************************************************************************************************

// This function returns a time reference used to decide the button color.
QDateTime MainWindow::buttonColorReferenceTime(QPushButton *btn) const
{
    if (btn == nullptr)
        return QDateTime();

    bool selected =
        btn->property("selected").toBool();

    // return current time if btn is active, otherwise return lastDone time
    if (progressIsBeingTracked && selected)
    {
        return QDateTime::currentDateTime();
    }

    return btn->property("lastDone").toDateTime();
}

QPushButton *MainWindow::getSelectedStudyButton() const
{
    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : buttons)
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        if (btn->property("selected").toBool())
            return btn;
    }

    return nullptr;
}


// *****************************************************************************************************************
// TRAY ICON
// *****************************************************************************************************************
void MainWindow::trayIconActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger)
    {
        if (isMinimized())
            showNormal();

        // CHECK show but maximized?
        show();
        raise();
        activateWindow();
    }
}


// *****************************************************************************************************************
// HOTKEYS
// *****************************************************************************************************************

bool MainWindow::nativeEvent(
    const QByteArray &eventType,
    void *message,
    qintptr *result
    )
{
    // silence compiler warnings
    Q_UNUSED(eventType);
    Q_UNUSED(result);

    // Converts the generic void *message into a Windows MSG *.
    MSG *msg = static_cast<MSG *>(message);

    if (msg->message != WM_HOTKEY)
    {
        return QMainWindow::nativeEvent(
            eventType,
            message,
            result
            );
    }


    // qDebug() << "WM_HOTKEY received";

    switch (msg->wParam)
    {
        // REFACTOR maybe refactor this into separate functions for each hotkey to avoid having too much code in the switch cases and improve readability
    case FINISH_HOTKEY_ID:
    {

        finishCurrentStudy();
        return true;
    }
    default:
    {
        qDebug() << "Unknown hotkey ID:" << msg->wParam;
        break;
    }


    }


    return QMainWindow::nativeEvent(
        eventType,
        message,
        result
        );
}


void MainWindow::onStudyIsDoneBtnClicked()
{
    finishCurrentStudy();
}

void MainWindow::finishCurrentStudy()
{
    // qDebug() << "Shift + Alt + D pressed globally";

    QPushButton *selectedButton = nullptr;

    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    // finds currently active btn
    for (QPushButton *btn : std::as_const(buttons))
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        if (!btn->property("selected").toBool())
            continue;

        selectedButton = btn;
        break;
    }

    // breaks if no selected btn
    if (selectedButton == nullptr)
    {
        QMessageBox::information(
            this,
            "No selected topic",
            "No topic button was clicked yet."
            );

        // qDebug() << "Global hotkey pressed, but no selected topic exists";

        return;
    }

    if (selectedButton->property("appTitle").toString() == "Kindle")
        closeKindleBook();

    if (!activeChromeTopic.isEmpty()
        && !captureChromeTopic(activeChromeTopic, true))
        return;

    QDateTime lastDone =
        QDateTime::currentDateTime();

    selectedButton->setProperty("lastDone", lastDone);

    // remove selected
    selectedButton->setProperty("selected", false);

    // stop tracking progress since the topic is now done
    progressIsBeingTracked = false;

    // updates gui
    updateButtonColor(
        selectedButton,
        buttonColorReferenceTime(selectedButton)
        );

    checkTaskWithChance();

    // qDebug() << "Global hotkey pressed";
    // qDebug() << "Last done saved for" << selectedButton->objectName();

    statusBar() -> showMessage(
        QString("Finished '%1'")
            .arg(selectedButton->objectName())
        );

    writeSettings();

    if (isMinimized())
        showNormal();

    raise();
    activateWindow();

    // notification for user
    QMessageBox::information(
        this,
        "Topic finished",
        QString("Finished '%1'.")
            .arg(selectedButton->objectName())
        );
}

// *****************************************************************************************************************
// TASK TIMER
// *****************************************************************************************************************

// Returns elapsed progress toward the fixed 25-minute task trigger, from 0 to 1.
double MainWindow::calculateCurrentTaskChance() const
{
    if (!chanceStartTime.isValid())
        return 0.0;

    const double maxSeconds = static_cast<double>(kTaskIntervalMinutes) * 60.0;

    double elapsedSeconds = chanceStartTime.secsTo(QDateTime::currentDateTime());
    double progress = elapsedSeconds / maxSeconds;
    progress = qBound(0.0, progress, 1.0);
    return progress;
}

// Trigger the task at 25 minutes; otherwise refresh the progress display.
void MainWindow::checkTaskWithChance()
{
    if (taskIsTriggered)
    {
        updateCurrentChanceLabel();
        return;
    }

    if (!chanceStartTime.isValid())
    {
        chanceStartTime = QDateTime::currentDateTime();
        updateCurrentChanceLabel();
        writeSettings();
        return;
    }

    double progress = calculateCurrentTaskChance();

    if (progress >= 1.0)
    {
        doTaskTriggeredStuff();
        return;
    }

    // No random rolls: the task triggers only when the full 25 minutes have passed.
    updateCurrentChanceLabel();
}

// This function updates the UI to reflect that the task has been triggered, including setting the appropriate label text, enabling the task completion button, and saving the state to settings.
void MainWindow::doTaskTriggeredStuff()
{
    if (taskIsTriggered)
        return;

    taskIsTriggered = true;
    setProperty("taskHasStarted", false);

    ui->currentChanceLbl->setText("Task triggered!");
    ui->taskIsDoneBtn->setText("START TASK");

    ui->chanceProgressBar->setValue(100);
    ui->taskIsDoneBtn->setEnabled(true);

    writeSettings();
}

// Show elapsed progress toward the next fixed task trigger.
void MainWindow::updateCurrentChanceLabel()
{
    if (taskIsTriggered)
    {
        if (!property("taskHasStarted").toBool())
        {
            ui->currentChanceLbl->setText("Task triggered!");
            ui->chanceProgressBar->setValue(100);
            ui->taskIsDoneBtn->setText("START TASK");
            ui->taskIsDoneBtn->setEnabled(true);
            return;
        }

        const double progress = calculateCurrentTaskChance();
        ui->chanceProgressBar->setValue(static_cast<int>(progress * 100));

        if (progress >= 1.0)
        {
            ui->currentChanceLbl->setText("Task ready to complete!");
            ui->taskIsDoneBtn->setText("TASK COMPLETED");
            ui->taskIsDoneBtn->setEnabled(true);
        }
        else
        {
            const qint64 remainingSeconds = qBound(
                qint64(0),
                QDateTime::currentDateTime().secsTo(
                    chanceStartTime.addSecs(kTaskIntervalMinutes * 60)),
                qint64(kTaskIntervalMinutes * 60));

            ui->currentChanceLbl->setText(
                QString("Task in progress: %1:%2")
                    .arg(remainingSeconds / 60, 2, 10, QLatin1Char('0'))
                    .arg(remainingSeconds % 60, 2, 10, QLatin1Char('0')));
            ui->taskIsDoneBtn->setText("END TASK EARLY");
            ui->taskIsDoneBtn->setEnabled(true);
        }

        return;
    }

    double progress = calculateCurrentTaskChance();

    ui->currentChanceLbl->setText(QString("%1%").arg(progress * 100, 0, 'f', 1));
    ui->chanceProgressBar->setValue(static_cast<int>(progress * 100));

    if (progress >= 1.0)
        doTaskTriggeredStuff();
}


// *****************************************************************************************************************
// BTN UPDATE
// *****************************************************************************************************************

// This function updates the color of a study topic button based on the elapsed time since its reference time (either lastDone or current time if it's active). The color transitions from green to red as more time passes, with a configurable timespan. If the button has no valid reference time, it uses a default style. It also updates the button's stats labels after changing the color.
void MainWindow::updateButtonColor(QPushButton *btn, QDateTime clickedTime)
{
    bool selected = btn->property("selected").toBool();
    bool incomplete = btn->property("incomplete").toBool();

    int borderWidth = selected ? 3 : 1;

    QString borderStyle = "solid";

    QString borderColor = QString("rgba(255,255,255,%1)")
                              .arg(selected ? 230 : 80);

    updateIncompleteIndicator(btn, incomplete);

    if (!clickedTime.isValid())
    {
        btn->setStyleSheet(
            QString(
                "QPushButton {"
                "font-weight: 600;"
                "border: %1px %2 %3;"
                "border-radius: 4px;"
                "padding: 4px 28px;"
                "}"
                )
                .arg(borderWidth)
                .arg(borderStyle)
                .arg(borderColor)
            );
        return;
    }

    qint64 secondsElapsed = clickedTime.secsTo(QDateTime::currentDateTime());
    int timeSpanMinutes = ui->btnColorTimeSpanSpinbox->value();

    if (timeSpanMinutes <= 0)
        timeSpanMinutes = 1;

    double maxSeconds = static_cast<double>(timeSpanMinutes) * 60.0;
    double t = qMin(secondsElapsed / maxSeconds, 1.0);

    int r, g, b;

    if (t < 0.5)
    {
        double localT = t / 0.5;
        r = static_cast<int>(46  + (202 - 46)  * localT);
        g = static_cast<int>(125 + (138 - 125) * localT);
        b = static_cast<int>(50  + (4   - 50)  * localT);
    }
    else
    {
        double localT = (t - 0.5) / 0.5;
        r = static_cast<int>(202 + (183 - 202) * localT);
        g = static_cast<int>(138 + (28  - 138) * localT);
        b = static_cast<int>(4   + (28  - 4)   * localT);
    }

    btn->setStyleSheet(
        QString(
            "QPushButton {"
            "background-color: rgb(%1,%2,%3);"
            "color: rgb(255,255,255);"
            "font-weight: 600;"
            "border: %4px %5 %6;"
            "border-radius: 4px;"
            "padding: 4px 28px;"
            "}"
            )
            .arg(r)
            .arg(g)
            .arg(b)
            .arg(borderWidth)
            .arg(borderStyle)
            .arg(borderColor)
        );
}

// Updates everything in GUI if app is activated

bool MainWindow::event(QEvent *event)
{
    if (event->type() == QEvent::WindowActivate)
    {
        QList<QPushButton*> buttons = findChildren<QPushButton*>();

        for (QPushButton *btn : std::as_const(buttons))
        {
            if (!btn->property("trackedColorButton").toBool())
                continue;

            updateButtonColor(btn, buttonColorReferenceTime(btn));
        }

        updateCurrentChanceLabel();
    }

    // Passes the event to the normal Qt event handler.
    return QMainWindow::event(event);
}


// *****************************************************************************************************************
// SETTINGS READ/WRITE
// *****************************************************************************************************************

void MainWindow::readSettings()
{
    QSettings settings;

    // CHECK why are we doing logic here? instead of just reading, and handle logic to function so it is reusable

    // Ignore any previously saved variable interval.


    lastOpenedTopic = settings.value("lastOpenedTopic", "").toString();
    chanceStartTime = settings.value("chance/startTime", QDateTime::currentDateTime()).toDateTime();
    ui->btnColorTimeSpanSpinbox->setValue(settings.value("buttonColor/timeSpanMinutes", 120).toInt());
    ui->casualModeCb->setChecked(settings.value("casualMode", false).toBool());
    statusBar()->showMessage(settings.value("statusBar/message", "").toString());

    if (!chanceStartTime.isValid())
        chanceStartTime = QDateTime::currentDateTime();

    taskIsTriggered = settings.value("taskIsTriggered", false).toBool();
    setProperty("taskHasStarted", taskIsTriggered &&
                                      settings.value("taskHasStarted", false).toBool());

    if (taskIsTriggered)
    {
        // Normalize old saved "Move topic" triggers to tasks.
        ui->currentChanceLbl->setText("Task triggered!");
        ui->chanceProgressBar->setValue(100);
        ui->taskIsDoneBtn->setText("TASK COMPLETED");
        ui->taskIsDoneBtn->setEnabled(true);
    }
    else
    {
        ui->taskIsDoneBtn->setEnabled(false);
        ui->taskIsDoneBtn->setText("TASK COMPLETED");
    }

    progressIsBeingTracked = settings.value("studyButtons/progressIsBeingTracked", false).toBool();

    updateCurrentChanceLabel();
}

void MainWindow::writeSettings()
{

    if (ui->devModeCheckBox->isChecked())
    {
        qDebug() << "DEV MODE: writeSettings skipped";
        return;
    }

    QSettings settings;

    settings.setValue(
        "taskIntervalMinutes",
        kTaskIntervalMinutes
        );


    settings.setValue("lastOpenedTopic", lastOpenedTopic);
    settings.setValue("chance/startTime", chanceStartTime);
    settings.setValue("buttonColor/timeSpanMinutes", ui->btnColorTimeSpanSpinbox->value());
    settings.setValue("casualMode", ui->casualModeCb->isChecked());
    settings.setValue("statusBar/message", statusBar()->currentMessage());
    settings.setValue("taskIsTriggered", taskIsTriggered);
    settings.setValue("taskHasStarted", property("taskHasStarted").toBool());

    if (taskIsTriggered)
    {
        settings.setValue("taskTrigger/label", ui->currentChanceLbl->text());
        settings.setValue("taskTrigger/buttonText", ui->taskIsDoneBtn->text());
    }
    else
    {
        settings.remove("taskTrigger/label");
        settings.remove("taskTrigger/buttonText");
    }

    settings.setValue("studyButtons/progressIsBeingTracked", progressIsBeingTracked);

    QString activeStudyButtonName;
    bool hasTrackedStudyButtons = false;
    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : std::as_const(buttons))
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        hasTrackedStudyButtons = true;

        QDateTime lastClicked = btn->property("lastClicked").toDateTime();
        QDateTime lastDone = btn->property("lastDone").toDateTime();
        bool selected = btn->property("selected").toBool();

        if (progressIsBeingTracked && selected)
            activeStudyButtonName = btn->objectName();

        // Creates a settings path for this button.
        QString prefix = QString("studyButtons/%1/").arg(btn->objectName());

        // Save lastClicked only if valid.
        // Otherwise remove old saved value.
        if (lastClicked.isValid()) settings.setValue(prefix + "lastClicked", lastClicked);
        else settings.remove(prefix + "lastClicked");

        if (lastDone.isValid()) settings.setValue(prefix + "lastDone", lastDone);
        else settings.remove(prefix + "lastDone");

        settings.remove(prefix + "clickCount");
        settings.remove(prefix + "cumulativeSeconds");
        settings.remove(prefix + "isPaused");
        settings.remove(prefix + "pausedSeconds");
        settings.remove(prefix + "pauseStartedAt");

    }

    if (!hasTrackedStudyButtons)
        return;

    if (progressIsBeingTracked && !activeStudyButtonName.isEmpty())
        settings.setValue("studyButtons/activeStudyButtonName", activeStudyButtonName);
    else
    {
        settings.remove("studyButtons/activeStudyButtonName");
        settings.setValue("studyButtons/progressIsBeingTracked", false);
    }
}


// *****************************************************************************************************************
// click btn, reset, reopen last, etc
// *****************************************************************************************************************

bool MainWindow::activateWindowByTitle(const QString &target)
{
    HWND hwnd = FindWindowA(nullptr, nullptr);

    while (hwnd != nullptr)
    {
        char title[512];
        GetWindowTextA(hwnd, title, sizeof(title));

        if (title[0] != '\0')
        {
            QString t = QString::fromLatin1(title);

            if (t == target)
            {
                qDebug() << "Found window with exact title:" << target;
                ShowWindow(hwnd, SW_MAXIMIZE);
                SetForegroundWindow(hwnd);
                lastOpenedTopic = target;
                return true;
            }
        }

        hwnd = GetNextWindow(hwnd, GW_HWNDNEXT);
    }

    qDebug() << "Window with exact title" << target << "not found.";
    return false;
}
void MainWindow::resetChanceTimer()
{
    chanceStartTime = QDateTime::currentDateTime();
    writeSettings();
}

void MainWindow::onTaskIsDoneBtnClicked()
{
    if (!taskIsTriggered)
        return;

    if (!property("taskHasStarted").toBool())
    {
        setProperty("taskHasStarted", true);
        chanceStartTime = QDateTime::currentDateTime();
        updateCurrentChanceLabel();
        writeSettings();
        return;
    }

    if (calculateCurrentTaskChance() < 1.0)
    {
        const QDateTime startedAt = chanceStartTime;
        if (QMessageBox::warning(this, "End task early",
                                 "This task has not reached 25 minutes. End it early?",
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
            != QMessageBox::Yes)
            return;

        if (!taskIsTriggered || !property("taskHasStarted").toBool()
            || chanceStartTime != startedAt)
            return;
    }

    taskIsTriggered = false;
    setProperty("taskHasStarted", false);
    resetChanceTimer();
    ui->taskIsDoneBtn->setEnabled(false);
    ui->taskIsDoneBtn->setText("TASK COMPLETED");
    updateCurrentChanceLabel();
    // The task interval is always 25 minutes, including after completion.
    writeSettings();
}


void MainWindow::closeEvent(QCloseEvent *event)
{
    if (chromeBusy)
    {
        event->ignore();
        return;
    }
    if (allowClose)
    {
        writeSettings();
        QMainWindow::closeEvent(event);
        return;
    }
    event->ignore();
    if (syncBusy)
    {
        QMessageBox::information(this, "Cloud sync", "Wait for the current cloud sync to finish before closing.");
        return;
    }
    if (!cloudBaselineValid || ui->devModeCheckBox->isChecked())
    {
        if (QMessageBox::warning(this, "Cloud sync",
                "The cloud was not loaded successfully or dev mode is enabled. "
                "Close without saving to the cloud? Unsaved topic edits will be lost.",
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes)
        {
            if (!activeChromeTopic.isEmpty() && !captureChromeTopic(activeChromeTopic, true))
                return;
            allowClose = true;
            writeSettings();
            QMainWindow::closeEvent(event);
        }
        return;
    }
    if (!activeChromeTopic.isEmpty() && !captureChromeTopic(activeChromeTopic, true))
        return;
    writeSettings();
    closeAfterSync = true;
    if (!syncTopicsWithSupabase(true, true))
        closeAfterSync = false;
}

void MainWindow::onReopenLastTopicBtnClicked()
{
    if (lastOpenedTopic.isEmpty())
    {
        QMessageBox::information(this, "No topic", "No topic was opened yet.");
        return;
    }

    QPushButton *topic = findChild<QPushButton *>(lastOpenedTopic);
    if (topic && topic->property("trackedColorButton").toBool()
        && (topic->property("appTitle").toString() == "Chrome"
            || topic->property("appTitle").toString() == "Kindle"))
    {
        handleStudyButtonClicked(topic);
        return;
    }
    const QString target = topic && topic->property("trackedColorButton").toBool()
        ? topic->property("displayName").toString() : lastOpenedTopic;
    if (!activateWindowByTitle(target))
    {
        QMessageBox::warning(this, "Topic not found", QString("Could not find a window with title '%1'.").arg(target));
    }
    else if (topic && topic->property("trackedColorButton").toBool())
        lastOpenedTopic = topic->objectName();
}

void MainWindow::onResetTopicsBtnClicked()
{
    QSettings settings;
    // IMPROVE hacky shit right here
    bool devMode =
        ui->devModeCheckBox->isChecked();

    QMessageBox confirmationBox;
    confirmationBox.setWindowTitle("Reset topics");
    confirmationBox.setText("Reset all topic statistics and ordering?");
    confirmationBox.setIcon(QMessageBox::Question);
    confirmationBox.setStandardButtons(
        QMessageBox::Ok |
        QMessageBox::Cancel
        );

    confirmationBox.setDefaultButton(
        QMessageBox::Ok
        );

    if (confirmationBox.exec() != QMessageBox::Ok)
    {
        return;
    }

    taskIsTriggered = false;
    setProperty("taskHasStarted", false);
    ui->taskIsDoneBtn->setEnabled(false);
    ui->taskIsDoneBtn->setText("TASK COMPLETED");
    resetChanceTimer();
    updateCurrentChanceLabel();

    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : std::as_const(buttons))
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        btn->setProperty("lastClicked", QDateTime());
        btn->setProperty("lastDone", QDateTime());


        btn->setProperty("selected", false);

        updateButtonColor(
            btn,
            buttonColorReferenceTime(btn)
            );

        if (!devMode)
        {
            settings.remove(
                QString("studyButtons/%1")
                    .arg(btn->objectName())
                );
        }
    }

    for (auto it = priorityLayouts.begin();
         it != priorityLayouts.end();
         ++it)
    {
        QVBoxLayout *columnLayout = it.value();

        QList<QPushButton*> priorityButtons;

        for (int i = 0; i < columnLayout->count(); ++i)
        {
            QWidget *widget =
                columnLayout->itemAt(i)->widget();

            QPushButton *btn =
                qobject_cast<QPushButton*>(widget);

            if (!btn)
                continue;

            if (!btn->property("trackedColorButton").toBool())
                continue;

            priorityButtons.append(btn);
        }

        // Shuffle button order randomly inside each priority column.
        for (int i = priorityButtons.size() - 1; i > 0; --i)
        {
            int j = QRandomGenerator::global()->bounded(i + 1);
            priorityButtons.swapItemsAt(i, j);
        }

        for (QPushButton *btn : priorityButtons)
        {
            columnLayout->removeWidget(btn);

            int insertIndex =
                columnLayout->count() - 1;

            if (insertIndex < 0)
                insertIndex = 0;

            columnLayout->insertWidget(
                insertIndex,
                btn
                );
        }
    }

    progressIsBeingTracked = false;

    if (!devMode)
    {
        settings.remove("studyButtons/activeStudyButtonName");
        settings.setValue("studyButtons/progressIsBeingTracked", false);
    }

    statusBar()->showMessage("Topics reset");

    saveStudyButtonOrder();
    writeSettings();
}

// *****************************************************************************************************************
// STUDY BTNS SETUP
// *****************************************************************************************************************

void MainWindow::setupStudyButtons()
{
    QList<StudyButton> buttons = defaultStudyButtons();

    QFontMetrics metrics(ui->productionViewContainer->font());

    int maxButtonWidth = 0;
    int maxButtonHeight = 0;

    for (const StudyButton &button : buttons)
    {
        QString wrappedText = formatButtonText(button.name);
        QSize textSize = metrics.size(Qt::TextShowMnemonic, wrappedText);
        maxButtonWidth = qMax(maxButtonWidth, textSize.width());
        maxButtonHeight = qMax(maxButtonHeight, textSize.height());
    }

    maxButtonWidth += 64;
    maxButtonHeight += 20;

    const int columnGap = 32;

    QWidget *studyButtonsContainer = ui->studyButtonsContainer;

    QHBoxLayout *mainLayout = new QHBoxLayout(studyButtonsContainer);
    mainLayout->setSpacing(columnGap);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);

    QSet<int> priorities;

    for (const StudyButton &button : buttons)
        priorities.insert(button.priority);

    QList<int> sortedPriorities = priorities.values();
    std::sort(sortedPriorities.begin(), sortedPriorities.end());

    for (int priority : sortedPriorities)
    {
        QWidget *columnWidget = new QWidget(studyButtonsContainer);
        columnWidget->setMinimumWidth(maxButtonWidth);
        columnWidget->setMaximumWidth(maxButtonWidth);

        QVBoxLayout *columnLayout = new QVBoxLayout(columnWidget);
        columnLayout->setSpacing(10);
        columnLayout->setContentsMargins(0, 0, 0, 0);
        columnLayout->setAlignment(Qt::AlignTop | Qt::AlignHCenter);

        QLabel *title = new QLabel(QString("Priority %1").arg(priority), columnWidget);
        title->setMinimumWidth(maxButtonWidth);
        title->setMaximumWidth(maxButtonWidth);
        title->setAlignment(Qt::AlignCenter);

        columnLayout->addWidget(title);
        priorityLayouts.insert(priority, columnLayout);
        mainLayout->addWidget(columnWidget);
    }

    int studyButtonIndex = 0;

    for (const StudyButton &button : buttons)
    {
        QPushButton *btn = new QPushButton(formatButtonText(button.name), studyButtonsContainer);

        QFont font = btn->font();
        font.setWeight(QFont::DemiBold);
        btn->setFont(font);

        btn->setObjectName(button.name);
        btn->setMinimumSize(maxButtonWidth, maxButtonHeight);
        btn->setMaximumSize(maxButtonWidth, maxButtonHeight);
        btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

        btn->setProperty("trackedColorButton", true);
        btn->setProperty("selected", false);
        btn->setProperty("incomplete", false);
        btn->setProperty("hasTopicNotes", !QSettings().value(
                                                          QString("topicNotes/%1").arg(button.name)).toString().trimmed().isEmpty());
        btn->setProperty("priority", button.priority);
        btn->setProperty("displayName", button.name);
        btn->setProperty("appTitle", button.appTitle);
        btn->setProperty("originalIndex", studyButtonIndex);
        ++studyButtonIndex;

        priorityLayouts[button.priority]->addWidget(btn);

        connect(btn, &QPushButton::clicked, this, [this, btn]()
                {
                    handleStudyButtonClicked(btn);
                });
    }

    for (QVBoxLayout *columnLayout : std::as_const(priorityLayouts))
        columnLayout->addStretch();
}

void MainWindow::restoreStudyButtonSettings()
{
    QSettings settings;

    QString activeStudyButtonName = settings.value("studyButtons/activeStudyButtonName", "").toString();
    bool restoredActiveStudyButton = false;
    QList<QPushButton*> createdButtons = findChildren<QPushButton*>();

    for (QPushButton *btn : std::as_const(createdButtons))
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        QString prefix = QString("studyButtons/%1/").arg(btn->objectName());
        QDateTime lastClicked = settings.value(prefix + "lastClicked").toDateTime();
        QDateTime lastDone = settings.value(prefix + "lastDone").toDateTime();

        bool isActiveButton = progressIsBeingTracked && !activeStudyButtonName.isEmpty() && btn->objectName() == activeStudyButtonName && lastClicked.isValid();
        btn->setProperty("selected", isActiveButton);

        if (isActiveButton)
        {
            restoredActiveStudyButton = true;
            loadTopicNotes(btn->objectName());
        }

        btn->setProperty("lastClicked", lastClicked);
        btn->setProperty("lastDone", lastDone);

        updateButtonColor(btn, buttonColorReferenceTime(btn));
    }

    if (progressIsBeingTracked && !restoredActiveStudyButton)
    {
        progressIsBeingTracked = false;

        // IMPROVE hacky shit again!
        if (!ui->devModeCheckBox->isChecked())
        {
            settings.remove("studyButtons/activeStudyButtonName");
            settings.setValue("studyButtons/progressIsBeingTracked", false);
        }
    }

    for (auto it = priorityLayouts.begin(); it != priorityLayouts.end(); ++it)
    {
        QVBoxLayout *columnLayout = it.value();

        if (!columnLayout)
            continue;

        QList<QPushButton*> touchedButtons;
        QList<QPushButton*> untouchedButtons;

        for (int i = 0; i < columnLayout->count(); ++i)
        {
            QWidget *widget =
                columnLayout->itemAt(i)->widget();

            QPushButton *btn =
                qobject_cast<QPushButton*>(widget);

            if (!btn)
                continue;

            if (!btn->property("trackedColorButton").toBool())
                continue;

            QDateTime lastDone =
                btn->property("lastDone").toDateTime();

            if (lastDone.isValid())
                touchedButtons.append(btn);
            else
                untouchedButtons.append(btn);
        }

        std::sort(
            touchedButtons.begin(),
            touchedButtons.end(),
            [](QPushButton *a, QPushButton *b)
            {
                return
                    a->property("lastDone").toDateTime()
                    <
                    b->property("lastDone").toDateTime();
            }
            );

        for (int i = untouchedButtons.size() - 1; i > 0; --i)
        {
            int j =
                QRandomGenerator::global()->bounded(i + 1);

            untouchedButtons.swapItemsAt(i, j);
        }

        QList<QPushButton*> finalOrder =
            untouchedButtons + touchedButtons;

        for (QPushButton *btn : finalOrder)
        {
            columnLayout->removeWidget(btn);

            int insertIndex =
                columnLayout->count() - 1;

            if (insertIndex < 0)
                insertIndex = 0;

            columnLayout->insertWidget(
                insertIndex,
                btn
                );
        }
    }
    if (settings.contains("studyButtons/order"))
        reorderStudyButtons(settings.value("studyButtons/order").toStringList());
}

QStringList MainWindow::studyButtonOrder() const
{
    QStringList order;
    for (QVBoxLayout *column : priorityLayouts)
        for (int i = 0; i < column->count(); ++i)
        {
            auto *btn = qobject_cast<QPushButton *>(column->itemAt(i)->widget());
            if (btn && btn->property("trackedColorButton").toBool())
                order.append(btn->objectName());
        }
    return order;
}

void MainWindow::reorderStudyButtons(const QStringList &order)
{
    QMap<QString, int> ranks;
    for (int i = 0; i < order.size(); ++i)
        ranks.insert(order.at(i), i);
    for (QVBoxLayout *column : priorityLayouts)
    {
        QList<QPushButton *> buttons;
        for (int i = 0; i < column->count(); ++i)
        {
            auto *btn = qobject_cast<QPushButton *>(column->itemAt(i)->widget());
            if (btn && btn->property("trackedColorButton").toBool())
                buttons.append(btn);
        }
        std::stable_sort(buttons.begin(), buttons.end(), [&ranks, &order](QPushButton *a, QPushButton *b) {
            return ranks.value(a->objectName(), order.size()) < ranks.value(b->objectName(), order.size());
        });
        for (QPushButton *btn : std::as_const(buttons))
        {
            column->removeWidget(btn);
            column->insertWidget(qMax(0, column->count() - 1), btn);
        }
    }
}

void MainWindow::saveStudyButtonOrder()
{
    if (!ui->devModeCheckBox->isChecked())
        QSettings().setValue("studyButtons/order", studyButtonOrder());
}

bool MainWindow::isValidChromeSnapshot(const QJsonObject &snapshot) const
{
    if (!snapshot.value("tabs").isArray() || !snapshot.value("groups").isArray())
        return false;
    const QJsonArray tabs = snapshot.value("tabs").toArray();
    const QJsonArray groups = snapshot.value("groups").toArray();
    if (tabs.size() > 2000 || groups.size() > tabs.size())
        return false;
    const QSet<QString> colors{"grey", "blue", "red", "yellow", "green", "pink", "purple", "cyan", "orange"};
    for (const QJsonValue &value : groups)
    {
        const QJsonObject group = value.toObject();
        if (!value.isObject() || !group.value("title").isString()
            || !colors.contains(group.value("color").toString())
            || !group.value("collapsed").isBool())
            return false;
    }
    QSet<int> usedGroups;
    int activeCount = 0;
    for (const QJsonValue &value : tabs)
    {
        const QJsonObject tab = value.toObject();
        const QJsonValue group = tab.value("group");
        if (!value.isObject() || !tab.value("url").isString() || tab.value("url").toString().isEmpty()
            || !tab.value("pinned").isBool() || !tab.value("active").isBool()
            || (!group.isNull() && (!group.isDouble() || group.toDouble() != group.toInt()
                                    || group.toInt() < 0 || group.toInt() >= groups.size())))
            return false;
        if (!group.isNull())
            usedGroups.insert(group.toInt());
        activeCount += tab.value("active").toBool() ? 1 : 0;
    }
    return activeCount <= 1 && usedGroups.size() == groups.size();
}

bool MainWindow::chromeRequest(const QJsonObject &command, QJsonObject &result,
                               const std::function<bool()> &prepare)
{
    if (chromeBusy || syncBusy)
        return false;
    chromeBusy = true;
    const QStringList paths{
        qEnvironmentVariable("PROGRAMFILES") + "\\Google\\Chrome\\Application\\chrome.exe",
        qEnvironmentVariable("PROGRAMFILES(X86)") + "\\Google\\Chrome\\Application\\chrome.exe",
        qEnvironmentVariable("LOCALAPPDATA") + "\\Google\\Chrome\\Application\\chrome.exe"
    };
    for (const QString &path : paths)
        if (QFileInfo::exists(path))
        {
            QProcess::startDetached(path, {"--no-startup-window"});
            break;
        }
    QString error;
    const bool success = chromeBridge->request(command, result, error, prepare);
    chromeBusy = false;
    if (!success)
        QMessageBox::warning(this, "Chrome topic", error);
    return success;
}

bool MainWindow::captureChromeTopic(const QString &topic, bool closeWindow)
{
    QJsonObject result;
    if (!chromeRequest({{"action", "capture"}, {"topic", topic}}, result))
        return false;
    if (!result.value("found").toBool())
    {
        if (QMessageBox::warning(this, "Chrome topic",
                "The topic's Chrome window could not be found. Its latest tab changes may be lost. "
                "Continue using the previously saved tabs?",
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return false;
        activeChromeTopic.clear();
        return true;
    }
    const QJsonObject snapshot = result.value("snapshot").toObject();
    if (!isValidChromeSnapshot(snapshot))
    {
        QMessageBox::warning(this, "Chrome topic", "Chrome returned invalid tab data; the window was not closed.");
        return false;
    }
    QSettings settings;
    settings.setValue("topicTabs/" + topic, QJsonDocument(snapshot).toJson(QJsonDocument::Compact));
    settings.sync();
    if (settings.status() != QSettings::NoError)
    {
        QMessageBox::warning(this, "Chrome topic", "Could not save tabs locally; the window was not closed.");
        return false;
    }
    if (closeWindow)
    {
        if (!chromeRequest({{"action", "close"}, {"topic", topic}, {"expected", snapshot}}, result))
            return false;
        activeChromeTopic.clear();
    }
    return true;
}

bool MainWindow::openChromeTopic(QPushButton *button, bool onlyIfSaved)
{
    const QString topic = button->objectName();
    QSettings settings;
    const QString key = "topicTabs/" + topic;
    if (onlyIfSaved && !settings.contains(key))
        return true;
    QJsonObject result;
    if (!settings.contains(key))
    {
        QList<ChromeWindow> windows;
        EnumWindows(collectChromeWindows, reinterpret_cast<LPARAM>(&windows));
        std::stable_sort(windows.begin(), windows.end(), [](const ChromeWindow &a, const ChromeWindow &b) {
            return QString::localeAwareCompare(a.title, b.title) < 0;
        });
        QStringList choices{"Start with a new empty window"};
        for (const ChromeWindow &window : std::as_const(windows))
            choices.append(window.title);
        bool ok = false;
        const QString choice = QInputDialog::getItem(this, "Import Chrome window",
            "Choose a named Chrome window to import for " + button->property("displayName").toString()
                + ", or start empty:", choices, 0, false, &ok);
        if (!ok)
            return false;
        const int index = choices.indexOf(choice) - 1;
        if (index >= 0)
        {
            const HWND handle = windows.at(index).handle;
            if (!chromeRequest({{"action", "focused"}}, result, [handle]() {
                    if (!IsWindow(handle))
                        return false;
                    if (IsIconic(handle))
                        ShowWindow(handle, SW_RESTORE);
                    return SetForegroundWindow(handle) && GetForegroundWindow() == handle;
                }))
                return false;
            const QString expected = QString::number(reinterpret_cast<quintptr>(handle));
            if (result.value("_foregroundWindow").toString() != expected
                || !result.value("windowId").isDouble())
            {
                QMessageBox::warning(this, "Chrome topic",
                                     "The selected Chrome window lost focus. Nothing was imported; try again.");
                return false;
            }
            if (!chromeRequest({{"action", "adopt"}, {"topic", topic},
                                {"windowId", result.value("windowId")}}, result))
                return false;
            const QJsonObject snapshot = result.value("snapshot").toObject();
            if (!isValidChromeSnapshot(snapshot))
            {
                QMessageBox::warning(this, "Chrome topic", "Chrome returned invalid tab data.");
                return false;
            }
            settings.setValue(key, QJsonDocument(snapshot).toJson(QJsonDocument::Compact));
            settings.sync();
            if (settings.status() != QSettings::NoError)
            {
                QMessageBox::warning(this, "Chrome topic", "Could not save the imported tabs locally.");
                return false;
            }
        }
    }
    QJsonObject snapshot{{"tabs", QJsonArray{}}, {"groups", QJsonArray{}}};
    if (settings.contains(key))
    {
        snapshot = QJsonDocument::fromJson(settings.value(key).toByteArray()).object();
        if (!isValidChromeSnapshot(snapshot))
        {
            QMessageBox::warning(this, "Chrome topic", "The locally saved tabs are invalid; nothing was opened.");
            return false;
        }
    }
    if (!chromeRequest({{"action", "open"}, {"topic", topic}, {"snapshot", snapshot}}, result))
        return false;
    activeChromeTopic = topic;
    return true;
}

void MainWindow::closeKindleBook()
{
    if (kindleTimer)
    {
        kindleTimer->stop();
        kindleTimer->deleteLater();
    }
    if (kindleOverlay)
        kindleOverlay->close();
    const HWND handle = findWindowOfProcess("Kindle.exe");
    if (!handle)
        return;
    if (IsIconic(handle))
        ShowWindowAsync(handle, SW_RESTORE);
    for (int i = 0; i < 10 && GetForegroundWindow() != handle; ++i)
    {
        forceForeground(handle);
        Sleep(50);
    }
    if (GetForegroundWindow() != handle)
        return;
    INPUT keys[4]{};
    const WORD sequence[4] = {VK_CONTROL, 'W', 'W', VK_CONTROL};
    for (int i = 0; i < 4; ++i)
    {
        keys[i].type = INPUT_KEYBOARD;
        keys[i].ki.wVk = sequence[i];
        keys[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
    }
    SendInput(4, keys, sizeof(INPUT));
}

bool MainWindow::openKindleTopic(QPushButton *btn)
{
    const QString encodedCover = btn->property("kindleCover").toString();
    const QImage cover = QImage::fromData(QByteArray::fromBase64(encodedCover.toLatin1()), "PNG");
    if (!encodedCover.isEmpty() && cover.isNull())
    {
        QMessageBox::warning(this, "Kindle topic",
            "The saved book cover image is invalid. Set it again in Options > Edit Topics.");
        return false;
    }

    if (!findWindowOfProcess("Kindle.exe"))
    {
        const QString exe = qEnvironmentVariable("LOCALAPPDATA") + "/Amazon/Kindle/application/Kindle.exe";
        if (!QFileInfo::exists(exe) || !QProcess::startDetached(exe, {}))
        {
            QMessageBox::warning(this, "Kindle topic",
                "Could not start Kindle for PC. Check that it is installed.");
            return false;
        }
    }

    if (kindleTimer)
    {
        kindleTimer->stop();
        kindleTimer->deleteLater();
    }
    if (kindleOverlay)
        kindleOverlay->close();

    const QString topicName = btn->property("displayName").toString();
    auto *overlay = new QLabel(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                                            | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    overlay->setAttribute(Qt::WA_ShowWithoutActivating);
    overlay->setAttribute(Qt::WA_DeleteOnClose);
    overlay->setStyleSheet("QLabel { background-color: rgba(20, 20, 20, 235); color: white; "
                           "border: 2px solid #2e7d32; border-radius: 8px; padding: 14px 28px; "
                           "font-size: 20px; font-weight: bold; }");
    overlay->setAlignment(Qt::AlignCenter);
    kindleOverlay = overlay;
    // Keep the overlay out of the Kindle screenshot so it can't hide the cover.
    SetWindowDisplayAffinity(reinterpret_cast<HWND>(overlay->winId()), WDA_EXCLUDEFROMCAPTURE);

    struct SearchState
    {
        int attempts = 0;
        bool matching = false;
    };
    auto state = std::make_shared<SearchState>();
    auto *timer = new QTimer(this);
    kindleTimer = timer;
    const QPointer<QTimer> timerGuard(timer);
    const QPointer<QLabel> overlayGuard(overlay);

    auto finish = [timer, overlayGuard]() {
        timer->stop();
        timer->deleteLater();
        if (overlayGuard)
            overlayGuard->close();
    };
    auto showOverlay = [overlayGuard](const QString &text, HWND kindle) {
        if (!overlayGuard)
            return;
        overlayGuard->setText(text);
        overlayGuard->adjustSize();
        RECT rect{};
        if (kindle && GetWindowRect(kindle, &rect))
        {
            const double ratio = overlayGuard->devicePixelRatioF();
            const int x = rect.left + int(((rect.right - rect.left) - overlayGuard->width() * ratio) / 2);
            SetWindowPos(reinterpret_cast<HWND>(overlayGuard->winId()), HWND_TOPMOST, x, rect.top + 60, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE);
        }
        overlayGuard->show();
    };
    showOverlay(QString("Starting Kindle for \"%1\"...").arg(topicName), nullptr);

    connect(timer, &QTimer::timeout, this, [this, state, finish, showOverlay, timerGuard, cover, topicName]() {
        if (state->matching)
            return;
        ++state->attempts;
        const HWND handle = findWindowOfProcess("Kindle.exe");
        if (handle)
        {
            if (IsIconic(handle))
                ShowWindowAsync(handle, SW_RESTORE);
            ShowWindowAsync(handle, SW_MAXIMIZE);
            forceForeground(handle);
            if (GetForegroundWindow() == handle && state->attempts >= 3)
            {
                if (cover.isNull())
                {
                    finish();
                    return;
                }
                showOverlay(QString("Looking for \"%1\" in Kindle...").arg(topicName), handle);
                QPoint origin;
                const QImage screenshot = grabWindowImage(handle, &origin);
                state->matching = true;
                QThread *worker = QThread::create([this, screenshot, cover, origin, handle, state, finish,
                                                   timerGuard]() {
                    const auto match = findImage(screenshot, cover);
                    QMetaObject::invokeMethod(this, [state, finish, timerGuard, match, origin, handle, cover]() {
                        state->matching = false;
                        if (!timerGuard || !match)
                            return;
                        if (GetForegroundWindow() == handle)
                            doubleClickAt(origin + match->topLeft + QPoint(cover.width() / 2, cover.height() / 2));
                        finish();
                    }, Qt::QueuedConnection);
                });
                connect(worker, &QThread::finished, worker, &QObject::deleteLater);
                worker->start();
                return;
            }
        }
        else
            showOverlay(QString("Waiting for Kindle to start..."), nullptr);
        if (state->attempts >= 40)
        {
            finish();
            QMessageBox::warning(this, "Kindle topic",
                QString("Could not find the cover for '%1' in Kindle. Make sure Kindle is showing the "
                        "Library (not an open book), and set the cover again if Kindle's zoom changed.")
                    .arg(topicName));
        }
    });
    timer->start(500);
    return true;
}

void MainWindow::handleStudyButtonClicked(QPushButton *btn)
{
    if (chromeBusy || syncBusy)
        return;
    const QString app = btn->property("appTitle").toString();
    QPushButton *previousTopic = getSelectedStudyButton();
    if (previousTopic && previousTopic != btn && previousTopic->property("appTitle").toString() == "Kindle")
        closeKindleBook();
    if (app == "Chrome" || app == "Kindle")
    {
        if (!activeChromeTopic.isEmpty() && activeChromeTopic != btn->objectName()
            && !captureChromeTopic(activeChromeTopic, true))
            return;
        if (!openChromeTopic(btn, app == "Kindle"))
            return;
    }
    else if (!activeChromeTopic.isEmpty() && !captureChromeTopic(activeChromeTopic, true))
        return;
    if (app == "Kindle" && !openKindleTopic(btn))
        return;
    loadTopicNotes(btn->objectName());
    if (ui->casualModeCb->isChecked())
    {
        QString appTitle = btn->property("appTitle").toString();

        if (!appTitle.isEmpty())
        {
            if (appTitle == "Chrome" || appTitle == "Kindle")
                lastOpenedTopic = btn->objectName();
        }

        return;
    }

    QList<QPushButton*> buttons = findChildren<QPushButton*>();
    QPushButton *previousSelectedButton = nullptr;

    if (progressIsBeingTracked)
    {
        for (QPushButton *otherBtn : std::as_const(buttons))
        {
            if (!otherBtn->property("trackedColorButton").toBool()) continue;
            if (!otherBtn->property("selected").toBool()) continue;
            if (otherBtn == btn) continue;
            previousSelectedButton = otherBtn;
            break;
        }
    }

    if (previousSelectedButton != nullptr)
    {
        QDateTime lastDone = QDateTime::currentDateTime();
        previousSelectedButton->setProperty("lastDone", lastDone);

        previousSelectedButton->setProperty("selected", false);
    }

    for (QPushButton *otherBtn : std::as_const(buttons))
    {
        if (!otherBtn->property("trackedColorButton").toBool())
            continue;

        otherBtn->setProperty("selected", false);
        updateButtonColor(otherBtn, buttonColorReferenceTime(otherBtn));
    }

    btn->setProperty("selected", true);
    updateIncompleteTopicsList();
    // checkTaskWithChance();

    QDateTime now = QDateTime::currentDateTime();
    btn->setProperty("lastClicked", now);

    progressIsBeingTracked = true;


    updateButtonColor(btn, buttonColorReferenceTime(btn));

    int priority = btn->property("priority").toInt();
    QVBoxLayout *columnLayout = priorityLayouts.value(priority, nullptr);

    if (columnLayout != nullptr)
    {
        columnLayout->removeWidget(btn);
        int insertIndex = columnLayout->count() - 1;
        if (insertIndex < 0) insertIndex = 0;
        columnLayout->insertWidget(insertIndex, btn);
    }

    QString appTitle = btn->property("appTitle").toString();

    if (!appTitle.isEmpty())
    {
        if (appTitle == "Chrome" || appTitle == "Kindle")
            lastOpenedTopic = btn->objectName();
    }
    saveStudyButtonOrder();
    writeSettings();
}

void MainWindow::onUndoBtnClicked()
{
    QPushButton *selectedButton = nullptr;
    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : std::as_const(buttons))
    {
        if (!btn->property("trackedColorButton").toBool()) continue;
        if (!btn->property("selected").toBool()) continue;
        selectedButton = btn;
        break;
    }

    if (selectedButton == nullptr)
    {
        qDebug() << "Undo ignored: no selected topic exists";
        return;
    }

    selectedButton->setProperty("selected", false);

    progressIsBeingTracked = false;

    writeSettings();

    qDebug() << "Tracking undone for:" << selectedButton->objectName();
}

void MainWindow::saveTopicNotes()
{
    if (currentNotesTopic.isEmpty())
        return;

    QSettings settings;

    QString key = QString("topicNotes/%1")
                      .arg(currentNotesTopic);

    settings.setValue(
        key,
        ui->topicNotesEdit->toPlainText()
        );

    QPushButton *btn = findChild<QPushButton *>(currentNotesTopic);
    if (btn != nullptr &&
        btn->property("trackedColorButton").toBool())
    {
        btn->setProperty(
            "hasTopicNotes",
            !ui->topicNotesEdit->toPlainText().trimmed().isEmpty()
            );

        updateIncompleteIndicator(
            btn,
            btn->property("incomplete").toBool()
            );
    }
}

void MainWindow::loadTopicNotes(const QString &topicName)
{
    currentNotesTopic = topicName;

    QSettings settings;
    settings.setValue("selectedNotesTopic", topicName);

    QString key = QString("topicNotes/%1")
                      .arg(topicName);

    QSignalBlocker blocker(ui->topicNotesEdit);

    ui->topicNotesEdit->setPlainText(
        settings.value(key, "").toString()
        );

    QPushButton *btn = findChild<QPushButton *>(topicName);
    ui->topicNotesLbl->setText((btn ? btn->property("displayName").toString() : topicName) + " — Notes");

    ui->topicNotesEdit->setEnabled(true);

    if (btn != nullptr &&
        btn->property("trackedColorButton").toBool())
    {
        btn->setProperty(
            "hasTopicNotes",
            !ui->topicNotesEdit->toPlainText().trimmed().isEmpty()
            );

        updateIncompleteIndicator(
            btn,
            btn->property("incomplete").toBool()
            );
    }
}


void MainWindow::setTopicIncomplete(
    QPushButton *btn,
    bool incomplete
    )
{
    if (btn == nullptr)
        return;

    btn->setProperty("incomplete", incomplete);

    updateButtonColor(
        btn,
        buttonColorReferenceTime(btn)
        );

    updateIncompleteTopicsList();
    saveIncompleteTopics();
}

void MainWindow::toggleTopicIncomplete()
{
    QPushButton *btn = getSelectedStudyButton();

    if (btn == nullptr)
        return;

    bool incomplete =
        btn->property("incomplete").toBool();

    setTopicIncomplete(btn, !incomplete);
}

void MainWindow::updateIncompleteTopicsList()
{
    ui->incompleteTopicsList->clear();

    QList<QPushButton *> incompleteTopics;

    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : buttons)
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        if (!btn->property("incomplete").toBool())
            continue;

        incompleteTopics.append(btn);
    }

    std::sort(incompleteTopics.begin(), incompleteTopics.end(), [](QPushButton *a, QPushButton *b) {
        return QString::compare(a->property("displayName").toString(),
                                b->property("displayName").toString(), Qt::CaseInsensitive) < 0;
    });
    for (QPushButton *btn : std::as_const(incompleteTopics))
    {
        auto *item = new QListWidgetItem(btn->property("displayName").toString(), ui->incompleteTopicsList);
        item->setData(Qt::UserRole, btn->objectName());
    }

    ui->incompleteTopicsLbl->setText(
        QString("Incomplete topics (%1)")
            .arg(incompleteTopics.size())
        );

    QPushButton *selectedButton = getSelectedStudyButton();

    ui->markIncompleteBtn->setEnabled(
        selectedButton != nullptr
        );

    if (selectedButton != nullptr &&
        selectedButton->property("incomplete").toBool())
    {
        ui->markIncompleteBtn->setText(
            "UNMARK AS INCOMPLETE"
            );
    }
    else
    {
        ui->markIncompleteBtn->setText(
            "MARK AS INCOMPLETE"
            );
    }
}

void MainWindow::saveIncompleteTopics()
{
    if (ui->devModeCheckBox->isChecked())
        return;

    QSettings settings;

    QStringList incompleteTopics;

    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : buttons)
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        if (btn->property("incomplete").toBool())
            incompleteTopics.append(btn->objectName());
    }

    settings.setValue(
        "incompleteTopics",
        incompleteTopics
        );
}

void MainWindow::restoreIncompleteTopics()
{
    QSettings settings;

    QStringList incompleteTopics =
        settings.value("incompleteTopics").toStringList();

    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : buttons)
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        bool incomplete =
            incompleteTopics.contains(btn->objectName());

        btn->setProperty("incomplete", incomplete);

        updateButtonColor(
            btn,
            buttonColorReferenceTime(btn)
            );
    }

    updateIncompleteTopicsList();
}

void MainWindow::setupCloudSyncControls()
{
    auto *layout = new QVBoxLayout(ui->optionsView);
    ui->optionsViewContainer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    layout->addWidget(ui->optionsViewContainer, 0, Qt::AlignLeft);
    auto *group = new QGroupBox("Cloud sync", ui->optionsView);
    auto *buttons = new QHBoxLayout(group);
    saveAllToCloudButton = new QPushButton("Save everything to cloud", group);
    saveAllToCloudButton->setObjectName("saveAllToCloudButton");
    loadAllFromCloudButton = new QPushButton("Load everything from cloud", group);
    loadAllFromCloudButton->setObjectName("loadAllFromCloudButton");
    buttons->addWidget(saveAllToCloudButton);
    buttons->addWidget(loadAllFromCloudButton);
    buttons->addStretch();
    layout->addWidget(group, 0, Qt::AlignLeft);
    auto *chromeGroup = new QGroupBox("Chrome topic windows", ui->optionsView);
    auto *chromeLayout = new QHBoxLayout(chromeGroup);
    auto *pairButton = new QPushButton("Copy Chrome extension pairing code", chromeGroup);
    chromeLayout->addWidget(pairButton);
    layout->addWidget(chromeGroup, 0, Qt::AlignLeft);
    layout->addStretch();
    connect(pairButton, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(chromeBridge->pairingCode());
        QMessageBox::information(this, "Chrome extension",
            "Pairing code copied. Paste it into the MyWindowsApp extension in Chrome.");
    });
    connect(saveAllToCloudButton, &QPushButton::clicked, this,
            [this]() { syncTopicsWithSupabase(true); });
    connect(loadAllFromCloudButton, &QPushButton::clicked, this,
            [this]() { syncTopicsWithSupabase(false); });
}

void MainWindow::setupTopicDetailsView()
{
    auto *view = new QWidget(ui->viewsStack);
    view->setObjectName("topicDetailsView");
    auto *viewLayout = new QVBoxLayout(view);
    auto *group = new QGroupBox("Topic details", view);
    auto *layout = new QVBoxLayout(group);
    layout->addWidget(new QLabel("Double-click a name or priority to edit it. Changes apply immediately; "
                                 "use Options to save or load everything.", group));
    auto *filters = new QHBoxLayout;
    topicNameFilter = new QLineEdit(group);
    topicNameFilter->setObjectName("topicNameFilter");
    topicNameFilter->setPlaceholderText("Filter by topic name");
    topicNameFilter->setMaximumWidth(280);
    topicPriorityFilter = new QComboBox(group);
    topicPriorityFilter->setObjectName("topicPriorityFilter");
    topicPriorityFilter->addItem("All priorities", 0);
    for (int priority = 1; priority <= 99; ++priority)
        topicPriorityFilter->addItem(QString("Priority %1").arg(priority), priority);
    filters->addWidget(topicNameFilter);
    filters->addWidget(topicPriorityFilter);
    filters->addStretch();
    layout->addLayout(filters);

    auto *content = new QHBoxLayout;
    topicDetailsTable = new QTableWidget(group);
    topicDetailsTable->setObjectName("topicDetailsTable");
    topicDetailsTable->setColumnCount(4);
    topicDetailsTable->setHorizontalHeaderLabels({"Name", "Priority", "App", "Kindle book cover"});
    topicDetailsTable->verticalHeader()->hide();
    topicDetailsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    topicDetailsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    topicDetailsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    topicDetailsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    topicDetailsTable->horizontalHeader()->setSectionsClickable(false);
    topicDetailsTable->setColumnWidth(1, 80);
    topicDetailsTable->setColumnWidth(2, 90);
    topicDetailsTable->setMinimumWidth(640);
    topicDetailsTable->setItemDelegateForColumn(1, new PriorityDelegate(topicDetailsTable));
    topicDetailsTable->setItemDelegateForColumn(2, new AppDelegate(topicDetailsTable));
    topicDetailsTable->setSortingEnabled(true);
    topicDetailsTable->sortItems(1, Qt::AscendingOrder);
    content->addWidget(topicDetailsTable, 1);
    auto *summaryGroup = new QGroupBox("Topics by priority", group);
    auto *summaryLayout = new QVBoxLayout(summaryGroup);
    topicPrioritySummary = new QTextEdit(summaryGroup);
    topicPrioritySummary->setObjectName("topicPrioritySummary");
    topicPrioritySummary->setReadOnly(true);
    summaryLayout->addWidget(topicPrioritySummary);
    content->addWidget(summaryGroup, 1);
    layout->addLayout(content, 1);
    viewLayout->addWidget(group);
    ui->viewsStack->addWidget(view);
    auto *action = ui->menuOptions->addAction("Edit Topics");
    action->setObjectName("actionEditTopics");
    connect(action, &QAction::triggered, this, [this, view]() {
        ui->viewsStack->setCurrentWidget(view);
    });
    connect(topicDetailsTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int column) {
        if (column == 3)
            editTopicCover(row);
    });
    connect(topicNameFilter, &QLineEdit::textChanged, this, &MainWindow::updateTopicDetailsFilter);
    connect(topicPriorityFilter, &QComboBox::currentIndexChanged, this, &MainWindow::updateTopicDetailsFilter);
    connect(topicDetailsTable, &QTableWidget::itemChanged, this, &MainWindow::updateTopicDetailsFilter);
    connect(topicDetailsTable, &QTableWidget::itemChanged, this, [this]() {
        if (topicEditPending)
            return;
        topicEditPending = true;
        QTimer::singleShot(0, this, [this]() { applyPendingTopicEdits(); });
    });
    refreshTopicDetailsTable();
}

void MainWindow::editTopicCover(int row)
{
    QTableWidgetItem *item = topicDetailsTable->item(row, 3);
    if (!item)
        return;
    QMessageBox box(this);
    box.setWindowTitle("Kindle book cover");
    box.setText("Open Kindle's Library, screenshot just the book's cover (Win+Shift+S), "
                "then paste it here. The app finds this image on screen and double-clicks it.");
    QPushButton *paste = box.addButton("Paste from clipboard", QMessageBox::AcceptRole);
    QPushButton *file = box.addButton("Choose image file...", QMessageBox::AcceptRole);
    QPushButton *clear = box.addButton("Clear", QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == clear)
    {
        item->setData(Qt::UserRole, QString());
        return;
    }
    QImage image;
    if (box.clickedButton() == paste)
        image = QApplication::clipboard()->image();
    else if (box.clickedButton() == file)
    {
        const QString path = QFileDialog::getOpenFileName(this, "Book cover image", {},
                                                          "Images (*.png *.jpg *.jpeg *.bmp)");
        if (path.isEmpty())
            return;
        image.load(path);
    }
    else
        return;
    if (image.isNull() || image.width() < 24 || image.height() < 24
        || image.width() > 1000 || image.height() > 1400)
    {
        QMessageBox::warning(this, "Kindle book cover",
                             "No usable image found. The cover should be an image between 24 px and about 1000 px.");
        return;
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.convertToFormat(QImage::Format_RGB32).save(&buffer, "PNG");
    item->setData(Qt::UserRole, QString::fromLatin1(bytes.toBase64()));
}

void MainWindow::refreshTopicDetailsTable()
{
    QList<QPushButton *> buttons;
    for (QPushButton *btn : findChildren<QPushButton *>())
        if (btn->property("trackedColorButton").toBool())
            buttons.append(btn);
    QSignalBlocker blocker(topicDetailsTable);
    topicDetailsTable->setSortingEnabled(false);
    topicDetailsTable->clearContents();
    topicDetailsTable->setRowCount(buttons.size());
    for (int row = 0; row < buttons.size(); ++row)
    {
        QPushButton *btn = buttons.at(row);
        auto *name = new QTableWidgetItem(btn->property("displayName").toString());
        name->setData(Qt::UserRole, btn->objectName());
        topicDetailsTable->setItem(row, 0, name);
        auto *priority = new QTableWidgetItem;
        priority->setData(Qt::EditRole, btn->property("priority").toInt());
        topicDetailsTable->setItem(row, 1, priority);
        topicDetailsTable->setItem(row, 2, new QTableWidgetItem(
            btn->property("appTitle").toString() == "Kindle" ? "Kindle" : "Chrome"));
        auto *cover = new QTableWidgetItem(btn->property("kindleCover").toString().isEmpty()
            ? "Not set (double-click)" : "Set (double-click to change)");
        cover->setFlags(cover->flags() & ~Qt::ItemIsEditable);
        cover->setData(Qt::UserRole, btn->property("kindleCover").toString());
        if (!btn->property("kindleCover").toString().isEmpty())
            cover->setToolTip(QString("<img src=\"data:image/png;base64,%1\">")
                                  .arg(btn->property("kindleCover").toString()));
        topicDetailsTable->setItem(row, 3, cover);
    }
    topicDetailsTable->setSortingEnabled(true);
    topicDetailsTable->sortItems(1, Qt::AscendingOrder);
    updateTopicDetailsFilter();
}

void MainWindow::updateTopicDetailsFilter()
{
    const QString nameFilter = topicNameFilter->text().trimmed();
    const int priorityFilter = topicPriorityFilter->currentData().toInt();
    QMap<int, QStringList> groups;
    for (int row = 0; row < topicDetailsTable->rowCount(); ++row)
    {
        const QTableWidgetItem *name = topicDetailsTable->item(row, 0);
        const QTableWidgetItem *priority = topicDetailsTable->item(row, 1);
        const bool matches = name && priority
            && name->text().contains(nameFilter, Qt::CaseInsensitive)
            && (!priorityFilter || priority->data(Qt::EditRole).toInt() == priorityFilter);
        topicDetailsTable->setRowHidden(row, !matches);
        if (matches)
            groups[priority->data(Qt::EditRole).toInt()].append(name->text());
    }
    QStringList summary;
    for (auto it = groups.begin(); it != groups.end(); ++it)
    {
        it.value().sort(Qt::CaseInsensitive);
        QStringList topics;
        for (const QString &name : std::as_const(it.value()))
            topics.append(name.toHtmlEscaped());
        summary.append(QString("<p style=\"margin-top: 12px; margin-bottom: 4px; "
                               "font-weight: bold;\">Priority %1 (%2)</p>"
                               "<p style=\"margin-top: 0; margin-bottom: 0; margin-left: 12px;\">%3</p>")
                           .arg(it.key()).arg(it.value().size()).arg(topics.join("<br>")));
    }
    if (summary.isEmpty())
        topicPrioritySummary->setPlainText("No matching topics.");
    else
        topicPrioritySummary->setHtml(summary.join(""));
}

bool MainWindow::applyPendingTopicEdits()
{
    if (!topicEditPending)
        return true;
    topicEditPending = false;
    const QJsonObject details = topicDetailsFromTable();
    if (details.isEmpty() || !isValidTopicDetails(details))
    {
        refreshTopicDetailsTable();
        QMessageBox::warning(this, "Topic details", "Each topic needs a unique, non-empty name and a valid priority.");
        return false;
    }
    applyTopicDetails(details);
    return true;
}

QJsonObject MainWindow::topicDetailsFromTable() const
{
    QJsonObject details = loadedTopicDetails;
    QSet<QString> names;
    for (int row = 0; row < topicDetailsTable->rowCount(); ++row)
    {
        QTableWidgetItem *item = topicDetailsTable->item(row, 0);
        QTableWidgetItem *priority = topicDetailsTable->item(row, 1);
        QTableWidgetItem *app = topicDetailsTable->item(row, 2);
        QTableWidgetItem *book = topicDetailsTable->item(row, 3);
        if (!item || !priority || !app || !book)
            return {};
        const QString name = item->text().trimmed();
        if (name.isEmpty() || names.contains(name.toCaseFolded()))
            return {};
        names.insert(name.toCaseFolded());
        details.insert(item->data(Qt::UserRole).toString(),
                       QJsonObject{{"name", name}, {"priority", priority->data(Qt::EditRole).toInt()},
                                   {"app", app->text() == "Kindle" ? "Kindle" : "Chrome"},
                                   {"cover", book->data(Qt::UserRole).toString()}});
    }
    return details;
}

bool MainWindow::isValidTopicDetails(const QJsonObject &details) const
{
    for (auto it = details.constBegin(); it != details.constEnd(); ++it)
    {
        const QJsonObject detail = it.value().toObject();
        const QJsonValue name = detail.value("name");
        const QJsonValue priority = detail.value("priority");
        if (!it.value().isObject() || !name.isString() || name.toString().trimmed().isEmpty()
            || !priority.isDouble() || priority.toDouble() != priority.toInt()
            || priority.toInt() < 1 || priority.toInt() > 99
            || (detail.contains("app") && detail.value("app").toString() != "Chrome"
                && detail.value("app").toString() != "Kindle")
            || (detail.contains("cover") && (!detail.value("cover").isString()
                                             || detail.value("cover").toString().size() > 2000000)))
            return false;
    }
    return true;
}

void MainWindow::applyTopicDetails(const QJsonObject &details)
{
    const QStringList previousOrder = QSettings().value("studyButtons/order", studyButtonOrder()).toStringList();
    QList<QPushButton *> buttons;
    QMap<QString, StudyButton> defaults;
    for (const StudyButton &button : defaultStudyButtons())
        defaults.insert(button.name, button);
    for (QPushButton *btn : findChildren<QPushButton *>())
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;
        const QJsonObject detail = details.value(btn->objectName()).toObject();
        const StudyButton fallback = defaults.value(btn->objectName());
        const QString name = detail.isEmpty() ? fallback.name : detail.value("name").toString();
        const int priority = detail.isEmpty() ? fallback.priority : detail.value("priority").toInt();
        btn->setProperty("displayName", name);
        btn->setProperty("priority", priority);
        btn->setProperty("appTitle", detail.contains("app") ? detail.value("app").toString() : fallback.appTitle);
        btn->setProperty("kindleCover", detail.value("cover").toString());
        btn->setText(formatButtonText(name));
        buttons.append(btn);
    }
    std::sort(buttons.begin(), buttons.end(), [](QPushButton *a, QPushButton *b) {
        return a->property("originalIndex").toInt() < b->property("originalIndex").toInt();
    });

    auto *mainLayout = qobject_cast<QHBoxLayout *>(ui->studyButtonsContainer->layout());
    for (QPushButton *btn : std::as_const(buttons))
        btn->setParent(ui->studyButtonsContainer);
    while (QLayoutItem *item = mainLayout->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    priorityLayouts.clear();

    QFontMetrics metrics(ui->productionViewContainer->font());
    int width = 0;
    int height = 0;
    QSet<int> priorities;
    for (QPushButton *btn : std::as_const(buttons))
    {
        const QSize size = metrics.size(Qt::TextShowMnemonic, btn->text());
        width = qMax(width, size.width());
        height = qMax(height, size.height());
        priorities.insert(btn->property("priority").toInt());
    }
    width += 64;
    height += 20;
    QList<int> sortedPriorities = priorities.values();
    std::sort(sortedPriorities.begin(), sortedPriorities.end());
    for (int priority : std::as_const(sortedPriorities))
    {
        auto *column = new QWidget(ui->studyButtonsContainer);
        column->setFixedWidth(width);
        auto *columnLayout = new QVBoxLayout(column);
        columnLayout->setSpacing(10);
        columnLayout->setContentsMargins(0, 0, 0, 0);
        columnLayout->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
        auto *title = new QLabel(QString("Priority %1").arg(priority), column);
        title->setFixedWidth(width);
        title->setAlignment(Qt::AlignCenter);
        columnLayout->addWidget(title);
        priorityLayouts.insert(priority, columnLayout);
        mainLayout->addWidget(column);
    }
    for (QPushButton *btn : std::as_const(buttons))
    {
        btn->setFixedSize(width, height);
        priorityLayouts.value(btn->property("priority").toInt())->addWidget(btn);
        btn->show();
    }
    for (QVBoxLayout *column : std::as_const(priorityLayouts))
        column->addStretch();
    reorderStudyButtons(previousOrder);
    saveStudyButtonOrder();
    if (!currentNotesTopic.isEmpty())
        loadTopicNotes(currentNotesTopic);
    updateIncompleteTopicsList();
    refreshTopicDetailsTable();
}

QJsonObject MainWindow::topicSnapshot() const
{
    QSettings settings;
    QJsonObject topics;
    for (QPushButton *btn : findChildren<QPushButton *>())
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        const QString name = btn->objectName();
        QJsonObject topic;
        topic.insert("notes", settings.value(QString("topicNotes/%1").arg(name)).toString());
        topic.insert("incomplete", btn->property("incomplete").toBool());
        const QString tabsKey = "topicTabs/" + name;
        if (settings.contains(tabsKey))
        {
            const QJsonObject tabs = QJsonDocument::fromJson(settings.value(tabsKey).toByteArray()).object();
            topic.insert("browser", tabs);
        }
        topics.insert(name, topic);
    }
    return topics;
}

QJsonObject MainWindow::appStateSnapshot() const
{
    QJsonObject buttons;
    QString activeTopic;
    for (QPushButton *btn : findChildren<QPushButton *>())
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;
        const QDateTime clicked = btn->property("lastClicked").toDateTime();
        const QDateTime done = btn->property("lastDone").toDateTime();
        buttons.insert(btn->objectName(), QJsonObject{
            {"lastClicked", clicked.isValid() ? QJsonValue(clicked.toUTC().toString(Qt::ISODateWithMs)) : QJsonValue(QJsonValue::Null)},
            {"lastDone", done.isValid() ? QJsonValue(done.toUTC().toString(Qt::ISODateWithMs)) : QJsonValue(QJsonValue::Null)}});
        if (progressIsBeingTracked && btn->property("selected").toBool())
            activeTopic = btn->objectName();
    }
    return QJsonObject{
        {"version", 1},
        {"lastOpenedTopic", lastOpenedTopic},
        {"notesTopic", currentNotesTopic},
        {"chanceStartTime", chanceStartTime.toUTC().toString(Qt::ISODateWithMs)},
        {"colorTimeSpanMinutes", ui->btnColorTimeSpanSpinbox->value()},
        {"casualMode", ui->casualModeCb->isChecked()},
        {"statusMessage", statusBar()->currentMessage()},
        {"taskIsTriggered", taskIsTriggered},
        {"taskHasStarted", property("taskHasStarted").toBool()},
        {"progressIsBeingTracked", progressIsBeingTracked},
        {"activeTopic", activeTopic},
        {"order", QJsonArray::fromStringList(studyButtonOrder())},
        {"buttons", buttons}};
}

QJsonObject MainWindow::cloudSnapshot() const
{
    return QJsonObject{{"topics", topicSnapshot()}, {"app_state", appStateSnapshot()},
                       {"details", topicDetailsFromTable()}};
}

bool MainWindow::isValidAppState(const QJsonObject &state) const
{
    const auto validDate = [](const QJsonValue &value, bool nullable) {
        return (nullable && value.isNull())
            || (value.isString() && QDateTime::fromString(value.toString(), Qt::ISODateWithMs).isValid());
    };
    const QJsonValue minutes = state.value("colorTimeSpanMinutes");
    if (!state.value("version").isDouble() || state.value("version").toDouble() != 1
        || !state.value("lastOpenedTopic").isString() || !state.value("notesTopic").isString()
        || !validDate(state.value("chanceStartTime"), false)
        || !minutes.isDouble() || minutes.toDouble() != minutes.toInt()
        || minutes.toInt() < ui->btnColorTimeSpanSpinbox->minimum()
        || minutes.toInt() > ui->btnColorTimeSpanSpinbox->maximum()
        || !state.value("casualMode").isBool() || !state.value("statusMessage").isString()
        || !state.value("taskIsTriggered").isBool() || !state.value("taskHasStarted").isBool()
        || !state.value("progressIsBeingTracked").isBool() || !state.value("activeTopic").isString()
        || !state.value("buttons").isObject() || !state.value("order").isArray()
        || (state.value("taskHasStarted").toBool() && !state.value("taskIsTriggered").toBool()))
        return false;

    const QJsonObject buttons = state.value("buttons").toObject();
    for (auto it = buttons.constBegin(); it != buttons.constEnd(); ++it)
    {
        if (!it.value().isObject())
            return false;
        const QJsonObject button = it.value().toObject();
        if (!validDate(button.value("lastClicked"), true) || !validDate(button.value("lastDone"), true))
            return false;
    }
    QSet<QString> ordered;
    for (const QJsonValue &item : state.value("order").toArray())
    {
        if (!item.isString() || item.toString().isEmpty() || ordered.contains(item.toString())
            || !buttons.contains(item.toString()))
            return false;
        ordered.insert(item.toString());
    }
    if (ordered.size() != buttons.size())
        return false;
    const QString active = state.value("activeTopic").toString();
    if (state.value("progressIsBeingTracked").toBool())
    {
        QPushButton *button = findChild<QPushButton *>(active);
        if (active.isEmpty() || !button || !button->property("trackedColorButton").toBool()
            || !buttons.contains(active) || buttons.value(active).toObject().value("lastClicked").isNull())
            return false;
    }
    else if (!active.isEmpty())
        return false;

    const QString notesTopic = state.value("notesTopic").toString();
    if (!notesTopic.isEmpty())
    {
        QPushButton *button = findChild<QPushButton *>(notesTopic);
        if (!button || !button->property("trackedColorButton").toBool())
            return false;
    }
    return true;
}

bool MainWindow::applyAppState(const QJsonObject &state)
{
    QSettings settings;
    settings.setValue("lastOpenedTopic", state.value("lastOpenedTopic").toString());
    settings.setValue("selectedNotesTopic", state.value("notesTopic").toString());
    settings.setValue("chance/startTime", QDateTime::fromString(state.value("chanceStartTime").toString(), Qt::ISODateWithMs));
    settings.setValue("buttonColor/timeSpanMinutes", state.value("colorTimeSpanMinutes").toInt());
    settings.setValue("casualMode", state.value("casualMode").toBool());
    settings.setValue("statusBar/message", state.value("statusMessage").toString());
    settings.setValue("taskIsTriggered", state.value("taskIsTriggered").toBool());
    settings.setValue("taskHasStarted", state.value("taskHasStarted").toBool());
    settings.setValue("studyButtons/progressIsBeingTracked", state.value("progressIsBeingTracked").toBool());
    QStringList order;
    for (const QJsonValue &value : state.value("order").toArray())
        order.append(value.toString());
    settings.setValue("studyButtons/order", order);
    const QString active = state.value("activeTopic").toString();
    if (active.isEmpty())
        settings.remove("studyButtons/activeStudyButtonName");
    else
        settings.setValue("studyButtons/activeStudyButtonName", active);

    const QJsonObject buttons = state.value("buttons").toObject();
    for (QPushButton *btn : findChildren<QPushButton *>())
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;
        const QJsonObject button = buttons.value(btn->objectName()).toObject();
        const QString prefix = QString("studyButtons/%1/").arg(btn->objectName());
        for (const QString &field : {QStringLiteral("lastClicked"), QStringLiteral("lastDone")})
        {
            const QJsonValue value = button.value(field);
            if (value.isString())
                settings.setValue(prefix + field, QDateTime::fromString(value.toString(), Qt::ISODateWithMs));
            else
                settings.remove(prefix + field);
        }
    }
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;

    const QSignalBlocker colorBlocker(ui->btnColorTimeSpanSpinbox);
    const QSignalBlocker casualBlocker(ui->casualModeCb);
    readSettings();
    restoreStudyButtonSettings();
    const QString notesTopic = state.value("notesTopic").toString();
    if (notesTopic.isEmpty())
    {
        currentNotesTopic.clear();
        QSettings().setValue("selectedNotesTopic", QString());
        const QSignalBlocker notesBlocker(ui->topicNotesEdit);
        ui->topicNotesEdit->clear();
        ui->topicNotesEdit->setEnabled(false);
        ui->topicNotesLbl->setText("No topic selected");
    }
    else
        loadTopicNotes(notesTopic);
    updateIncompleteTopicsList();
    return true;
}

void MainWindow::setCloudSyncBusy(bool busy)
{
    syncBusy = busy;
    if (!busy)
        closeAfterSync = false;
    saveAllToCloudButton->setEnabled(!busy);
    loadAllFromCloudButton->setEnabled(!busy);
    topicDetailsTable->setEnabled(!busy);
}

QByteArray MainWindow::localSyncFingerprint() const
{
    QJsonObject state = appStateSnapshot();
    QSettings settings;
    if (settings.contains("studyButtons/order"))
        state.insert("order", QJsonArray::fromStringList(settings.value("studyButtons/order").toStringList()));
    const QJsonObject local{{"topics", topicSnapshot()}, {"app_state", state}};
    return QCryptographicHash::hash(QJsonDocument(local).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex();
}

void MainWindow::rememberSyncFingerprint(const QUrl &baseUrl, const QString &userId, const QByteArray &fingerprint)
{
    QSettings settings;
    settings.setValue("cloudSync/project", baseUrl.toString());
    settings.setValue("cloudSync/userId", userId);
    settings.setValue("cloudSync/localFingerprint", fingerprint);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        QMessageBox::warning(this, "Cloud sync", "Cloud data was synchronized, but its local sync marker could not be saved.");
}

bool MainWindow::syncTopicsWithSupabase(bool save, bool automatic)
{
    if (syncBusy || chromeBusy)
        return false;
    if (!save && !activeChromeTopic.isEmpty())
    {
        QMessageBox::warning(this, "Cloud sync",
                             "Finish the open Chrome topic before loading cloud data.");
        return false;
    }
    if (!applyPendingTopicEdits())
        return false;
    if (ui->devModeCheckBox->isChecked())
    {
        QMessageBox::warning(this, "Cloud sync", "Disable dev mode before saving or loading topics.");
        return false;
    }
    if (save && !activeChromeTopic.isEmpty() && !captureChromeTopic(activeChromeTopic, false))
        return false;

    QString urlValue = qEnvironmentVariable("SUPABASE_URL");
    QByteArray apiKey = qgetenv("SUPABASE_ANON_KEY");
    if (urlValue.isEmpty() || apiKey.isEmpty())
    {
        const QString path = QDir(QCoreApplication::applicationDirPath()).filePath(".env");
        if (QFileInfo::exists(path))
        {
            QSettings config(path, QSettings::IniFormat);
            config.sync();
            if (config.status() != QSettings::NoError)
            {
                QMessageBox::warning(this, "Cloud sync", "Could not read the .env file: " + path);
                return false;
            }
            if (urlValue.isEmpty())
                urlValue = config.value("SUPABASE_URL").toString();
            if (apiKey.isEmpty())
                apiKey = config.value("SUPABASE_ANON_KEY").toString().toUtf8();
        }
    }
    const QUrl baseUrl(urlValue);
    if (!baseUrl.isValid() || baseUrl.scheme() != "https" || baseUrl.host().isEmpty()
        || !baseUrl.userInfo().isEmpty() || baseUrl.hasQuery() || baseUrl.hasFragment()
        || (baseUrl.path() != "/" && !baseUrl.path().isEmpty()) || apiKey.isEmpty())
    {
        QMessageBox::warning(this, "Cloud sync",
                             "Set SUPABASE_URL and SUPABASE_ANON_KEY in a .env file "
                             "next to the executable, or in the run environment.");
        return false;
    }

    const QJsonObject snapshot = cloudSnapshot();
    if (save)
    {
        const QJsonObject topics = snapshot.value("topics").toObject();
        for (auto it = topics.constBegin(); it != topics.constEnd(); ++it)
        {
            const QJsonObject topic = it.value().toObject();
            if (topic.contains("browser") && !isValidChromeSnapshot(topic.value("browser").toObject()))
            {
                QMessageBox::warning(this, "Cloud sync", "A locally saved Chrome tab list is invalid; nothing was saved.");
                return false;
            }
        }
    }
    if (snapshot.value("details").toObject().isEmpty()
        || !isValidTopicDetails(snapshot.value("details").toObject()))
    {
        QMessageBox::warning(this, "Topic details", "Each topic needs a unique, non-empty name.");
        return false;
    }
    if (save && !isValidAppState(snapshot.value("app_state").toObject()))
    {
        QMessageBox::warning(this, "Cloud sync", "The current app state is invalid and cannot be saved.");
        return false;
    }
    if (!automatic)
    {
        const QString warning = save
            ? "Replace the cloud data with the current topics, notes and app state?"
            : "Replace the current topics, notes and app state with the saved cloud data?";
        if (QMessageBox::question(this, "Cloud sync", warning,
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
            != QMessageBox::Yes)
            return false;
    }

    {
        QSettings settings;
        settings.sync();
        if (settings.status() != QSettings::NoError)
        {
            QMessageBox::warning(this, "Cloud sync", "Local settings could not be read or saved.");
            return false;
        }
    }
    automaticSync = automatic;
    if (automatic && !save)
        cloudBaselineValid = false;
    pendingSyncSnapshot = snapshot;
    pendingLocalFingerprint = localSyncFingerprint();
    setCloudSyncBusy(true);
    if (!startCloudAuthentication(save, snapshot, baseUrl, apiKey))
    {
        setCloudSyncBusy(false);
        return false;
    }
    return true;
}

bool MainWindow::requestSupabasePassword(bool save, const QJsonObject &snapshot,
                                         const QUrl &baseUrl, const QByteArray &apiKey)
{
    bool ok = false;
    const QString email = QInputDialog::getText(this, "Supabase sign in", "Email:",
                                                QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok)
        return false;
    if (email.isEmpty())
    {
        QMessageBox::warning(this, "Supabase sign in", "Enter an email address.");
        return false;
    }
    const QString password = QInputDialog::getText(this, "Supabase sign in", "Password:",
                                                   QLineEdit::Password, QString(), &ok);
    if (!ok)
        return false;
    if (password.isEmpty())
    {
        QMessageBox::warning(this, "Supabase sign in", "Enter a password.");
        return false;
    }
    authenticateSupabase(false, QJsonObject{{"email", email}, {"password", password}},
                         save, snapshot, baseUrl, apiKey);
    return true;
}

bool MainWindow::startCloudAuthentication(bool save, const QJsonObject &snapshot,
                                          const QUrl &baseUrl, const QByteArray &apiKey)
{
    const QString project = baseUrl.toString();
    if (authProject != project)
    {
        authProject = project;
        accessToken.clear();
        refreshToken.clear();
        authUserId.clear();
        accessTokenExpiry = {};
        cloudBaselineValid = false;
    }
    if (!accessToken.isEmpty() && !authUserId.isEmpty()
        && accessTokenExpiry > QDateTime::currentDateTimeUtc().addSecs(60))
    {
        finishTopicSync(save, accessToken, authUserId, snapshot, baseUrl, apiKey);
        return true;
    }
    if (refreshToken.isEmpty())
    {
        unsigned long error = 0;
        const CredentialReadResult result = readSupabaseRefreshToken(credentialTarget(baseUrl), refreshToken, error);
        if (result == CredentialReadResult::Error)
        {
            QMessageBox::warning(this, "Supabase sign in",
                                 QString("Windows Credential Manager could not read the saved sign-in (error %1).").arg(error));
            return false;
        }
    }
    if (!refreshToken.isEmpty())
    {
        authenticateSupabase(true, QJsonObject{{"refresh_token", QString::fromUtf8(refreshToken)}},
                             save, snapshot, baseUrl, apiKey);
        return true;
    }
    return requestSupabasePassword(save, snapshot, baseUrl, apiKey);
}

void MainWindow::authenticateSupabase(bool refresh, const QJsonObject &credentials, bool save,
                                     const QJsonObject &snapshot, const QUrl &baseUrl,
                                     const QByteArray &apiKey)
{
    QUrl url = baseUrl;
    url.setPath("/auth/v1/token");
    QUrlQuery query;
    query.addQueryItem("grant_type", refresh ? "refresh_token" : "password");
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setRawHeader("apikey", apiKey);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    QNetworkReply *reply = networkManager->post(request, QJsonDocument(credentials).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, save, snapshot, baseUrl, apiKey, refresh]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString error = reply->errorString();
        const bool succeeded = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        reply->deleteLater();
        const QJsonDocument document = QJsonDocument::fromJson(body);
        const QJsonObject auth = document.object();
        const QString token = auth.value("access_token").toString();
        const QString userId = auth.value("user").toObject().value("id").toString();
        const QByteArray nextRefreshToken = auth.value("refresh_token").toString().toUtf8();
        const int expiresIn = auth.value("expires_in").toInt();
        if (!succeeded && refresh && (status == 400 || status == 401))
        {
            refreshToken.clear();
            accessToken.clear();
            QMessageBox::information(this, "Supabase sign in", "The saved session expired. Sign in again.");
            if (!requestSupabasePassword(save, snapshot, baseUrl, apiKey))
                setCloudSyncBusy(false);
            return;
        }
        if (!succeeded || token.isEmpty() || userId.isEmpty() || nextRefreshToken.isEmpty() || expiresIn <= 0)
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Supabase sign in",
                                 succeeded ? "The sign-in response was invalid."
                                           : QString("Sign in failed (HTTP %1): %2").arg(status).arg(error));
            return;
        }
        accessToken = token;
        authUserId = userId;
        refreshToken = nextRefreshToken;
        accessTokenExpiry = QDateTime::currentDateTimeUtc().addSecs(expiresIn);
        unsigned long credentialError = 0;
        if (!writeSupabaseRefreshToken(credentialTarget(baseUrl), refreshToken, credentialError))
            QMessageBox::warning(this, "Supabase sign in",
                                 QString("Sign-in succeeded, but Windows Credential Manager could not remember it (error %1).")
                                     .arg(credentialError));
        finishTopicSync(save, token, userId, snapshot, baseUrl, apiKey);
    });
}

void MainWindow::finishTopicSync(bool save, const QString &accessToken, const QString &userId,
                                 const QJsonObject &snapshot, const QUrl &baseUrl,
                                 const QByteArray &apiKey)
{
    QUrl url(baseUrl);
    url.setPath("/rest/v1/rpc/mywindowsapp_load_snapshot");

    QNetworkRequest request(url);
    request.setRawHeader("apikey", apiKey);
    request.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);

    QNetworkReply *reply = networkManager->post(request, QByteArray("{}"));
    connect(reply, &QNetworkReply::finished, this, [this, reply, save, snapshot, userId, accessToken, baseUrl, apiKey]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString error = reply->errorString();
        const bool succeeded = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        reply->deleteLater();
        if (!succeeded)
        {
            setCloudSyncBusy(false);
            const QString hint = status == 400 || status == 404
                ? "\nRun supabase-full-sync.sql if you have not already done so." : QString();
            QMessageBox::warning(this, "Cloud sync",
                                 QString("Cloud load failed (HTTP %1): %2%3").arg(status).arg(error).arg(hint));
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Cloud sync", "The cloud response was invalid. Nothing was loaded.");
            return;
        }
        const QJsonObject cloud = document.object();
        if (!cloud.contains("topics") || !cloud.contains("app_state") || !cloud.contains("details"))
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Cloud sync", "The cloud response was invalid. Nothing was loaded.");
            return;
        }
        const QJsonValue topicsValue = cloud.value("topics");
        const QJsonValue stateValue = cloud.value("app_state");
        const QJsonValue detailsValue = cloud.value("details");
        const bool hasTopics = !topicsValue.isNull();
        const bool hasState = !stateValue.isNull();
        const bool hasDetails = !detailsValue.isNull();
        if ((hasTopics && !topicsValue.isObject())
            || (hasState && (!hasTopics || !stateValue.isObject() || !isValidAppState(stateValue.toObject())))
            || (hasDetails && (!detailsValue.isObject() || !isValidTopicDetails(detailsValue.toObject()))))
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Cloud sync", "The cloud snapshot is invalid or unsupported. Nothing was changed.");
            return;
        }
        const QJsonObject topics = topicsValue.toObject();
        for (auto it = topics.constBegin(); it != topics.constEnd(); ++it)
        {
            const QJsonObject topic = it.value().toObject();
            if (!it.value().isObject() || !topic.value("notes").isString()
                || !topic.value("incomplete").isBool()
                || (topic.contains("browser")
                    && (!topic.value("browser").isObject()
                        || !isValidChromeSnapshot(topic.value("browser").toObject()))))
            {
                setCloudSyncBusy(false);
                QMessageBox::warning(this, "Cloud sync", "The cloud snapshot is invalid. Nothing was changed.");
                return;
            }
        }
        if (save)
        {
            if (ui->devModeCheckBox->isChecked())
            {
                setCloudSyncBusy(false);
                QMessageBox::warning(this, "Cloud sync", "Disable dev mode before saving.");
                return;
            }
            if (topicDetailsLoaded && topicDetailsUserId != userId)
            {
                setCloudSyncBusy(false);
                QMessageBox::warning(this, "Cloud sync", "Topic details belong to a different account. Load with this account before saving.");
                return;
            }
            if (automaticSync && (!cloudBaselineValid || cloudBaselineUserId != userId
                                  || cloudBaselineProject != baseUrl.toString()))
            {
                setCloudSyncBusy(false);
                QMessageBox::warning(this, "Cloud sync", "Cloud data was not loaded for this account. Nothing was saved.");
                return;
            }
            if (cloudBaselineValid && cloudBaselineUserId == userId
                && cloudBaselineProject == baseUrl.toString() && cloud != cloudBaseline
                && QMessageBox::question(this, "Cloud sync",
                    "Cloud data changed on another computer since it was loaded. "
                    "Replace it with this computer's data?",
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            {
                setCloudSyncBusy(false);
                return;
            }
            if (hasDetails && !topicDetailsLoaded
                && QMessageBox::question(this, "Cloud sync",
                    "This account has saved topic details that have not been loaded in this session. "
                    "Saving will replace them with the topics currently displayed. Continue?",
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            {
                setCloudSyncBusy(false);
                return;
            }
            QJsonObject toSave = snapshot;
            QJsonObject details;
            const QJsonObject currentDetails = snapshot.value("details").toObject();
            for (auto it = currentDetails.constBegin(); it != currentDetails.constEnd(); ++it)
            {
                QPushButton *button = findChild<QPushButton *>(it.key());
                if (button && button->property("trackedColorButton").toBool())
                    details.insert(it.key(), it.value());
            }
            const QJsonObject remoteDetails = detailsValue.toObject();
            for (auto it = remoteDetails.constBegin(); it != remoteDetails.constEnd(); ++it)
                if (!details.contains(it.key()))
                    details.insert(it.key(), it.value());
            toSave.insert("details", details);

            QJsonObject currentTopics = snapshot.value("topics").toObject();
            for (auto it = topics.constBegin(); it != topics.constEnd(); ++it)
                if (!currentTopics.contains(it.key()))
                    currentTopics.insert(it.key(), it.value());
                else if (!currentTopics.value(it.key()).toObject().contains("browser")
                         && it.value().toObject().contains("browser"))
                {
                    QJsonObject currentTopic = currentTopics.value(it.key()).toObject();
                    currentTopic.insert("browser", it.value().toObject().value("browser"));
                    currentTopics.insert(it.key(), currentTopic);
                }
            toSave.insert("topics", currentTopics);

            if (hasState)
            {
                QJsonObject currentState = snapshot.value("app_state").toObject();
                QJsonObject currentButtons = currentState.value("buttons").toObject();
                const QJsonObject remoteState = stateValue.toObject();
                const QJsonObject remoteButtons = remoteState.value("buttons").toObject();
                QJsonArray order = currentState.value("order").toArray();
                for (const QJsonValue &item : remoteState.value("order").toArray())
                {
                    const QString name = item.toString();
                    if (!currentButtons.contains(name))
                    {
                        currentButtons.insert(name, remoteButtons.value(name));
                        order.append(name);
                    }
                }
                currentState.insert("buttons", currentButtons);
                currentState.insert("order", order);
                toSave.insert("app_state", currentState);
            }
            saveCloudSnapshot(accessToken, userId, toSave, cloud, baseUrl, apiKey);
            return;
        }
        if (ui->devModeCheckBox->isChecked() || cloudSnapshot() != snapshot)
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Cloud sync",
                                 "Local data changed or dev mode was enabled during the request. Nothing was loaded; try again.");
            return;
        }
        if (!hasTopics && !hasDetails)
        {
            cloudBaseline = cloud;
            cloudBaselineValid = true;
            cloudBaselineUserId = userId;
            cloudBaselineProject = baseUrl.toString();
            topicDetailsLoaded = true;
            topicDetailsUserId = userId;
            setCloudSyncBusy(false);
            if (!automaticSync)
                QMessageBox::information(this, "Cloud sync", "No cloud data exists for this account.");
            return;
        }
        if (automaticSync)
        {
            QSettings settings;
            const bool localIsSynced = settings.value("cloudSync/project").toString() == baseUrl.toString()
                && settings.value("cloudSync/userId").toString() == userId
                && settings.value("cloudSync/localFingerprint").toByteArray() == pendingLocalFingerprint;
            if (!localIsSynced
                && QMessageBox::question(this, "Cloud sync",
                    "This computer may have local changes that were not saved to the cloud. "
                    "Replace its current data with the cloud data?",
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            {
                setCloudSyncBusy(false);
                return;
            }
        }

        QSettings settings;
        QStringList incomplete = settings.value("incompleteTopics").toStringList();
        for (QPushButton *btn : findChildren<QPushButton *>())
        {
            if (!btn->property("trackedColorButton").toBool() || !topics.contains(btn->objectName()))
                continue;
            const QJsonObject topic = topics.value(btn->objectName()).toObject();
            const QString notes = topic.value("notes").toString();
            const bool isIncomplete = topic.value("incomplete").toBool();
            settings.setValue(QString("topicNotes/%1").arg(btn->objectName()), notes);
            if (topic.contains("browser"))
                settings.setValue("topicTabs/" + btn->objectName(),
                                  QJsonDocument(topic.value("browser").toObject()).toJson(QJsonDocument::Compact));
            incomplete.removeAll(btn->objectName());
            if (isIncomplete)
                incomplete.append(btn->objectName());
            btn->setProperty("incomplete", isIncomplete);
            btn->setProperty("hasTopicNotes", !notes.trimmed().isEmpty());
            updateButtonColor(btn, buttonColorReferenceTime(btn));
        }
        settings.setValue("incompleteTopics", incomplete);
        settings.sync();
        if (settings.status() != QSettings::NoError)
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Cloud sync", "Topics were loaded, but could not be saved to local settings.");
            return;
        }
        loadedTopicDetails = detailsValue.toObject();
        topicDetailsLoaded = true;
        topicDetailsUserId = userId;
        applyTopicDetails(loadedTopicDetails);
        if (hasState && !applyAppState(stateValue.toObject()))
        {
            setCloudSyncBusy(false);
            QMessageBox::warning(this, "Cloud sync", "Notes were loaded, but app state could not be saved to local settings.");
            return;
        }
        cloudBaseline = cloud;
        cloudBaselineValid = true;
        cloudBaselineUserId = userId;
        cloudBaselineProject = baseUrl.toString();
        rememberSyncFingerprint(baseUrl, userId, localSyncFingerprint());
        setCloudSyncBusy(false);
        if (!hasState)
        {
            if (!currentNotesTopic.isEmpty())
                loadTopicNotes(currentNotesTopic);
            updateIncompleteTopicsList();
            QMessageBox::information(this, "Cloud sync",
                                     "Available cloud data loaded. This account has no saved app state; the current local state was kept.");
        }
        else if (!hasDetails)
            QMessageBox::information(this, "Cloud sync", "Cloud data loaded. No topic details were saved, so built-in defaults are shown.");
        else if (!automaticSync)
            QMessageBox::information(this, "Cloud sync", "All cloud data loaded.");
    });
}

void MainWindow::saveCloudSnapshot(const QString &accessToken, const QString &userId,
                                   const QJsonObject &snapshot, const QJsonObject &expected,
                                   const QUrl &baseUrl,
                                   const QByteArray &apiKey)
{
    QUrl url(baseUrl);
    url.setPath("/rest/v1/rpc/mywindowsapp_save_snapshot_if_unchanged");
    QNetworkRequest request(url);
    request.setRawHeader("apikey", apiKey);
    request.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    const QJsonObject args{{"p_topics", snapshot.value("topics")},
                           {"p_app_state", snapshot.value("app_state")},
                           {"p_details", snapshot.value("details")},
                           {"p_expected", expected}};
    QNetworkReply *reply = networkManager->post(request, QJsonDocument(args).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, snapshot, userId, baseUrl]() {
        const bool shouldClose = closeAfterSync;
        setCloudSyncBusy(false);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString error = reply->errorString();
        const bool succeeded = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        reply->deleteLater();
        if (!succeeded)
        {
            const QString serverMessage = QJsonDocument::fromJson(body).object().value("message").toString();
            if (serverMessage == "MYWINDOWSAPP_SYNC_CONFLICT")
            {
                QMessageBox::warning(this, "Cloud sync",
                                     "Cloud data changed during the save. Nothing was overwritten; retry to review the conflict.");
                return;
            }
            const QString hint = status == 404 ? "\nRun supabase-auto-sync.sql if you have not already done so." : QString();
            QMessageBox::warning(this, "Cloud sync",
                                 QString("Cloud save failed (HTTP %1): %2%3").arg(status).arg(error).arg(hint));
            return;
        }
        const bool changedDuringSave = cloudSnapshot() != pendingSyncSnapshot;
        loadedTopicDetails = snapshot.value("details").toObject();
        topicDetailsLoaded = true;
        topicDetailsUserId = userId;
        cloudBaseline = QJsonObject{{"topics", snapshot.value("topics")},
                                    {"app_state", snapshot.value("app_state")},
                                    {"details", snapshot.value("details")}};
        cloudBaselineValid = true;
        cloudBaselineUserId = userId;
        cloudBaselineProject = baseUrl.toString();
        rememberSyncFingerprint(baseUrl, userId, pendingLocalFingerprint);
        if (shouldClose && changedDuringSave)
        {
            QMessageBox::warning(this, "Cloud sync", "Data changed during the save. The app remains open; close again to save those changes.");
            return;
        }
        if (shouldClose)
        {
            allowClose = true;
            close();
        }
        else if (!automaticSync)
            QMessageBox::information(this, "Cloud sync", "All data saved. Changes made during the request were not included.");
    });
}