#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "Helpers/buttonhelpers.h"
#include "Models/studybutton.h"
#include "Data/studybuttonrepository.h"
#include "rockwidget.h"

#include <QAction>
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

#define NOMINMAX
#include <windows.h>
#include "Models/dogownerrating.h"

namespace {
constexpr int kTaskIntervalMinutes = 25;
}

// constructor
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    // *****************************************************************************************************************
    // DEV / COURSE PRACTICE
    // *****************************************************************************************************************

    QVBoxLayout* layout = new QVBoxLayout(ui->coursePracticeView);

    RockWidget* rockWidget = new RockWidget(ui->coursePracticeView);
    layout->addWidget(rockWidget);


    // *****************************************************************************************************************
    // FEATURE / DOG OWNER RATING
    // *****************************************************************************************************************

    m_amountOfTimesOut = ui->amountOfTimesOutSb->value();
    m_cumulativeTimeOut = ui->cumulativeTimeOutSb->value();

    connect(
        ui->amountOfTimesOutSb,
        &QSpinBox::valueChanged,
        this,
        &MainWindow::amountOfTimesOutChanged
        );

    connect(
        ui->cumulativeTimeOutSb,
        &QSpinBox::valueChanged,
        this,
        &MainWindow::cumulativeTimeOutChanged
        );

    connect(
        ui->trainingSessionsAmountSb,
        &QSpinBox::valueChanged,
        this,
        &MainWindow::trainingSessionsAmountChanged
        );

    connect(this, &MainWindow::dogOwnerRatingChanged, this, [this]()
            {
                // qDebug() << "RECEIVING Dog owner rating changed. New score:" << m_dogOwnerRatingScore;
                ui->dogOwnerRatingScoreLbl->setText(
                    QString::number(m_dogOwnerRatingScore)
                    );
            });

    calculateDogOwnerRating();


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
                qDebug() << "fixed minutes for task chance:" << kTaskIntervalMinutes;

                chanceStartTime =
                    QDateTime::currentDateTime().addSecs(
                        -(kTaskIntervalMinutes * 60)
                        );

                doTaskTriggeredStuff();

                qDebug() << "progressIsBeingTracked:" << progressIsBeingTracked;

                QList<QPushButton*> buttons = findChildren<QPushButton*>();

                // loops through study btns to find the one being tracked and selected (if any), then prints debug info about it
                for (QPushButton *btn : std::as_const(buttons))
                {
                    if (!btn->property("trackedColorButton").toBool())
                        continue;

                    if (!btn->property("selected").toBool())
                        continue;

                    QDateTime lastClicked =
                        btn->property("lastClicked").toDateTime();

                    QDateTime now =
                        QDateTime::currentDateTime();

                    qint64 pausedSeconds =
                        btn->property("pausedSeconds").toLongLong();

                    bool isPaused =
                        btn->property("isPaused").toBool();

                    QDateTime pauseStartedAt =
                        btn->property("pauseStartedAt").toDateTime();

                    qint64 pausedSecondsIncludingCurrentPause =
                        pausedSeconds;

                    if (isPaused && pauseStartedAt.isValid())
                    {
                        qint64 currentPauseSeconds =
                            pauseStartedAt.secsTo(now);

                        if (currentPauseSeconds < 0)
                            currentPauseSeconds = 0;

                        pausedSecondsIncludingCurrentPause += currentPauseSeconds;
                    }

                    qint64 rawSeconds =
                        lastClicked.isValid()
                            ? lastClicked.secsTo(now)
                            : 0;

                    qint64 activeSeconds =
                        rawSeconds - pausedSecondsIncludingCurrentPause;

                    if (activeSeconds < 0)
                        activeSeconds = 0;

                    qDebug() << "Selected topic debug:"
                             << btn->objectName();

                    qDebug() << "isPaused:"
                             << isPaused;

                    qDebug() << "lastClicked:"
                             << lastClicked.toString("yyyy-MM-dd HH:mm:ss");

                    qDebug() << "pauseStartedAt:"
                             << pauseStartedAt.toString("yyyy-MM-dd HH:mm:ss");

                    qDebug() << "stored pausedSeconds:"
                             << pausedSeconds;

                    qDebug() << "pausedSeconds including current pause:"
                             << pausedSecondsIncludingCurrentPause;

                    qDebug() << "rawSeconds since lastClicked:"
                             << rawSeconds;

                    qDebug() << "activeSeconds excluding pauses:"
                             << activeSeconds;

                    qDebug() << "cumulativeSeconds:"
                             << btn->property("cumulativeSeconds").toLongLong();

                    return;
                }

                qDebug() << "No selected tracked topic found";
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

    if (!RegisterHotKey(hwnd, PAUSE_HOTKEY_ID, MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'F'))
    {
        qDebug() << "RegisterHotKey for Shift + Alt + F failed. Error:" << GetLastError();
    }
    // else
    // {
    //     qDebug() << "RegisterHotKey for Shift + Alt + F succeeded";
    // }


    // *****************************************************************************************************************
    // INITIAL UI STATE
    // *****************************************************************************************************************

    //Shows the production view first.
    ui->viewsStack->setCurrentWidget(ui->productionView);

    // Sets temporary label text before settings are loaded.
    // CHECK do this for other settings?
    ui->currentChanceLbl->setText("settings not read yet");
    ui->trackingStartedAtLbl->setText("Not started");

    setupStudyButtons();

    // CHECK why here and not before? right after setup
    readSettings();

    restoreStudyButtonSettings();

    auto calculateShitDoneTotalScore = [this]()
    {
        int tasksDone =
            ui->taskDoneAmountSb->value();

        int workoutMinutes =
            ui->workoutMinutesSb->value();

        double taskScore =
            std::min(
                tasksDone / 8.0,
                1.0
                );

        double workoutScore =
            std::min(
                workoutMinutes / 45.0,
                1.0
                );

        int finalScore =
            static_cast<int>(
                (
                    taskScore * 0.70 +
                    workoutScore * 0.30
                    ) * 100.0 + 0.5
                );

        ui->shitDoneTotalLbl->setText(
            QString::number(finalScore)
            );

        writeSettings();
    };

    connect(
        ui->taskDoneAmountSb,
        QOverload<int>::of(&QSpinBox::valueChanged),
        this,
        [calculateShitDoneTotalScore](int)
        {
            calculateShitDoneTotalScore();
        }
        );

    connect(
        ui->workoutMinutesSb,
        QOverload<int>::of(&QSpinBox::valueChanged),
        this,
        [calculateShitDoneTotalScore](int)
        {
            calculateShitDoneTotalScore();
        }
        );

    calculateShitDoneTotalScore();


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

                updateButtonStatsLabels(btn);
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
        ui->actionDevelopView,
        &QAction::triggered,
        this,
        [this]()
        {
            ui->viewsStack->setCurrentWidget(ui->dogOwnerRatingView);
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

    connect(
        ui->actionCoursePracticeView,
        &QAction::triggered,
        this,
        [this]()
        {
            ui->viewsStack->setCurrentWidget(ui->coursePracticeView);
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
                checkTaskWithChance();
            });
    taskTimer->start(1000);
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

    UnregisterHotKey(
        hwnd,
        PAUSE_HOTKEY_ID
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
    case PAUSE_HOTKEY_ID:
    {
        // for comments  of first part see prev hotkey
        // qDebug() << "Shift + Alt + F pressed globally";

        QPushButton *selectedButton = nullptr;

        QList<QPushButton*> buttons = findChildren<QPushButton*>();

        for (QPushButton *btn : std::as_const(buttons))
        {
            if (!btn->property("trackedColorButton").toBool())
                continue;

            if (!btn->property("selected").toBool())
                continue;

            selectedButton = btn;
            break;
        }

        if (selectedButton == nullptr)
        {
            qDebug() << "Pause hotkey ignored: no selected topic exists";
            return true;
        }

        if (!progressIsBeingTracked)
        {
            qDebug() << "Pause hotkey ignored: progressIsBeingTracked is false";
            return true;
        }

        QDateTime lastClicked =
            selectedButton->property("lastClicked").toDateTime();

        if (!lastClicked.isValid())
        {
            qDebug() << "Pause hotkey ignored: selected topic has no valid lastClicked"
                     << selectedButton->objectName();

            return true;
        }

        QDateTime now =
            QDateTime::currentDateTime();

        bool isPaused =
            selectedButton->property("isPaused").toBool();

        // pause/unpause logic
        if (!isPaused)
        {
            selectedButton->setProperty("isPaused", true);
            selectedButton->setProperty("pauseStartedAt", now);

            // CHECK is all of this necessary if not for debug? safe for the else branch

            // Read already accumulated pause time.
            qint64 pausedSeconds =
                selectedButton->property("pausedSeconds").toLongLong();

            // Calculate how much active time has happened so far.
            qint64 activeSecondsSoFar =
                lastClicked.secsTo(now) - pausedSeconds;

            if (activeSecondsSoFar < 0)
                activeSecondsSoFar = 0;

            // qDebug() << "Topic paused:"
            //          << selectedButton->objectName();

            // qDebug() << "Pause started at:"
            //          << now.toString("yyyy-MM-dd HH:mm:ss");

            // qDebug() << "Active seconds before pause:"
            //          << activeSecondsSoFar;

            // qDebug() << "Paused seconds already stored:"
            //          << pausedSeconds;

            statusBar() -> showMessage(
                QString("'%1' is paused.")
                    .arg(selectedButton->objectName())
                );
        }
        else
        {
            QDateTime pauseStartedAt =
                selectedButton->property("pauseStartedAt").toDateTime();

            qint64 pausedSecondsToAdd = 0;

            if (pauseStartedAt.isValid())
            {
                pausedSecondsToAdd =
                    pauseStartedAt.secsTo(now);

                if (pausedSecondsToAdd < 0)
                    pausedSecondsToAdd = 0;
            }

            qint64 pausedSeconds =
                selectedButton->property("pausedSeconds").toLongLong();

            pausedSeconds += pausedSecondsToAdd;

            selectedButton->setProperty("isPaused", false);
            selectedButton->setProperty("pauseStartedAt", QDateTime());
            selectedButton->setProperty("pausedSeconds", pausedSeconds);

            qint64 activeSecondsSoFar =
                lastClicked.secsTo(now) - pausedSeconds;

            if (activeSecondsSoFar < 0)
                activeSecondsSoFar = 0;

            // qDebug() << "Topic resumed:"
            //          << selectedButton->objectName();

            // qDebug() << "Pause ended at:"
            //          << now.toString("yyyy-MM-dd HH:mm:ss");

            // qDebug() << "Paused seconds added:"
            //          << pausedSecondsToAdd;

            // qDebug() << "Total paused seconds for this run:"
            //          << pausedSeconds;

            // qDebug() << "Active seconds so far, excluding pauses:"
            //          << activeSecondsSoFar;

            statusBar() -> showMessage(
                QString("'%1' is resumed.")
                    .arg(selectedButton->objectName())
                );
        }

        // CHECK is this really necessary? btn is still active anyway
        updateButtonColor(
            selectedButton,
            buttonColorReferenceTime(selectedButton)
            );

        // Refresh UI and save state.

        updateButtonStatsLabels(selectedButton);

        writeSettings();

        // Reads final pause state after toggling.

        bool topicIsNowPaused =
            selectedButton->property("isPaused").toBool();

        QMessageBox::information(
            this,
            topicIsNowPaused ? "Topic paused" : "Topic resumed",
            QString("You have %1 '%2'.")
                .arg(topicIsNowPaused ? "paused" : "resumed")
                .arg(selectedButton->objectName())
            );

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

    QDateTime lastClicked =
        selectedButton->property("lastClicked").toDateTime();

    // safety check
    if (!lastClicked.isValid())
    {
        QMessageBox::warning(
            this,
            "No last clicked time",
            QString("Selected topic '%1' has no valid lastClicked time.")
                .arg(selectedButton->objectName())
            );

        qDebug() << "Global hotkey pressed, but selected topic has no valid lastClicked";

        return;
    }

    QDateTime lastDone =
        QDateTime::currentDateTime();

    selectedButton->setProperty("lastDone", lastDone);

    qint64 pausedSeconds =
        selectedButton->property("pausedSeconds").toLongLong();

    bool isPaused =
        selectedButton->property("isPaused").toBool();

    QDateTime pauseStartedAt =
        selectedButton->property("pauseStartedAt").toDateTime();

    if (isPaused && pauseStartedAt.isValid())
    {
        qint64 finalPausedSeconds =
            pauseStartedAt.secsTo(lastDone);

        if (finalPausedSeconds < 0)
            finalPausedSeconds = 0;

        pausedSeconds += finalPausedSeconds;

        // qDebug() << "Finish pressed while topic was paused";
        // qDebug() << "Final paused seconds added:" << finalPausedSeconds;
    }

    qint64 elapsedSeconds =
        lastClicked.secsTo(lastDone) - pausedSeconds;

    if (elapsedSeconds < 0)
        elapsedSeconds = 0;

    // qDebug() << "Finish elapsed raw seconds:"
    //          << lastClicked.secsTo(lastDone);

    // qDebug() << "Finish elapsed paused seconds excluded:"
    //          << pausedSeconds;

    // qDebug() << "Finish elapsed active seconds:"
    //          << elapsedSeconds;


    // updates cumulative seconds by adding the elapsed seconds of this run to the previous cumulative seconds
    qint64 cumulativeSeconds =
        selectedButton->property("cumulativeSeconds").toLongLong();

    cumulativeSeconds += elapsedSeconds;

    selectedButton->setProperty("cumulativeSeconds", cumulativeSeconds);

    // resets pause-related properties
    selectedButton->setProperty("isPaused", false);
    selectedButton->setProperty("pauseStartedAt", QDateTime());
    selectedButton->setProperty("pausedSeconds", 0);

    // update elapsed time text for debug and message box
    qint64 elapsedHours =
        elapsedSeconds / 3600;

    qint64 elapsedMinutes =
        (elapsedSeconds % 3600) / 60;

    qint64 remainingSeconds =
        elapsedSeconds % 60;

    QString elapsedText =
        QString("%1h %2m %3s")
            .arg(elapsedHours)
            .arg(elapsedMinutes)
            .arg(remainingSeconds);

    // remove selected
    selectedButton->setProperty("selected", false);

    // stop tracking progress since the topic is now done
    progressIsBeingTracked = false;

    // updates gui
    updateButtonColor(
        selectedButton,
        buttonColorReferenceTime(selectedButton)
        );

    updateButtonStatsLabels(selectedButton);

    checkTaskWithChance();

    // qDebug() << "Global hotkey pressed";
    // qDebug() << "Last done saved for" << selectedButton->objectName();
    // qDebug() << "Elapsed between lastClicked and lastDone:" << elapsedText;

    statusBar() -> showMessage(
        QString("Finished '%1' in %2")
            .arg(selectedButton->objectName())
            .arg(elapsedText)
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
        QString("You spent %1 on '%2'.")
            .arg(elapsedText)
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
        return;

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

    ui->currentChanceLbl->setText("Task triggered!");
    ui->taskIsDoneBtn->setText("TASK COMPLETED");

    ui->chanceProgressBar->setValue(100);
    ui->taskIsDoneBtn->setEnabled(true);

    writeSettings();
}

// Show elapsed progress toward the next fixed task trigger.
void MainWindow::updateCurrentChanceLabel()
{
    if (taskIsTriggered)
    {
        if (!ui->taskIsDoneBtn->isEnabled())
            ui->taskIsDoneBtn->setEnabled(true);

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
    int borderWidth = selected ? 3 : 1;
    int borderAlpha = selected ? 230 : 80;

    if (!clickedTime.isValid())
    {
        btn->setStyleSheet(
            QString(
                "QPushButton {"
                "font-weight: 600;"
                "border: %1px solid rgba(255,255,255,%2);"
                "border-radius: 4px;"
                "padding: 4px 8px;"
                "}"
                )
                .arg(borderWidth)
                .arg(borderAlpha)
            );

        updateButtonStatsLabels(btn);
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
            "border: %4px solid rgba(255,255,255,%5);"
            "border-radius: 4px;"
            "padding: 4px 8px;"
            "}"
            )
            .arg(r)
            .arg(g)
            .arg(b)
            .arg(borderWidth)
            .arg(borderAlpha)
        );

    updateButtonStatsLabels(btn);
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
            updateButtonStatsLabels(btn);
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
    currentTaskIntervalMinutes = kTaskIntervalMinutes;

    ui->currentTaskMinutesLbl->setText(
        QString("%1").arg(currentTaskIntervalMinutes)
        );

    ui->studyNotes->setPlainText(settings.value("studyNotes", "").toString());
    ui->totalTodayLbl->setText(
        QString::number(
            settings.value("totalToday", 0).toInt()
            )
        );

    ui->taskDoneAmountSb->setValue(
        settings.value(
                    "shitDone/taskDoneAmount",
                    ui->taskDoneAmountSb->value()
                    ).toInt()
        );

    ui->workoutMinutesSb->setValue(
        settings.value(
                    "shitDone/workoutMinutes",
                    ui->workoutMinutesSb->value()
                    ).toInt()
        );

    lastOpenedTopic = settings.value("lastOpenedTopic", "").toString();
    chanceStartTime = settings.value("chance/startTime", QDateTime::currentDateTime()).toDateTime();
    ui->btnColorTimeSpanSpinbox->setValue(settings.value("buttonColor/timeSpanMinutes", 120).toInt());
    statusBar()->showMessage(settings.value("statusBar/message", "").toString());

    if (!chanceStartTime.isValid())
        chanceStartTime = QDateTime::currentDateTime();

    taskIsTriggered = settings.value("taskIsTriggered", false).toBool();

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
    trackingStartedAt = settings.value("trackingStartedAt", QDateTime()).toDateTime();

    if (trackingStartedAt.isValid())
        ui->trackingStartedAtLbl->setText(trackingStartedAt.toString("yyyy-MM-dd HH:mm:ss"));
    else
        ui->trackingStartedAtLbl->setText("Not started");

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

    settings.setValue("studyNotes", ui->studyNotes->toPlainText());
    settings.setValue(
        "totalToday",
        ui->totalTodayLbl->text().toInt()
        );

    settings.setValue(
        "shitDone/taskDoneAmount",
        ui->taskDoneAmountSb->value()
        );

    settings.setValue(
        "shitDone/workoutMinutes",
        ui->workoutMinutesSb->value()
        );

    settings.setValue(
        "shitDone/score",
        ui->shitDoneTotalLbl->text().toInt()
        );

    settings.setValue("lastOpenedTopic", lastOpenedTopic);
    settings.setValue("chance/startTime", chanceStartTime);
    settings.setValue("buttonColor/timeSpanMinutes", ui->btnColorTimeSpanSpinbox->value());
    settings.setValue("statusBar/message", statusBar()->currentMessage());
    settings.setValue("taskIsTriggered", taskIsTriggered);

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

    settings.setValue("trackingStartedAt", trackingStartedAt);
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
        int clickCount = btn->property("clickCount").toInt();
        qint64 cumulativeSeconds = btn->property("cumulativeSeconds").toLongLong();
        bool isPaused = btn->property("isPaused").toBool();
        QDateTime pauseStartedAt = btn->property("pauseStartedAt").toDateTime();
        qint64 pausedSeconds = btn->property("pausedSeconds").toLongLong();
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

        settings.setValue(prefix + "clickCount", clickCount);
        settings.setValue(prefix + "cumulativeSeconds", cumulativeSeconds);
        settings.setValue(prefix + "isPaused", isPaused);
        settings.setValue(prefix + "pausedSeconds", pausedSeconds);

        if (pauseStartedAt.isValid()) settings.setValue(prefix + "pauseStartedAt", pauseStartedAt);
        else settings.remove(prefix + "pauseStartedAt");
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
    int totalToday =
        ui->totalTodayLbl->text().toInt();

    ui->totalTodayLbl->setText(
        QString::number(totalToday + 1)
        );

    ui->taskDoneAmountSb->setValue(
        ui->taskDoneAmountSb->value() + 1
        );

    resetChanceTimer();
    taskIsTriggered = false;
    ui->taskIsDoneBtn->setEnabled(false);
    ui->taskIsDoneBtn->setText("TASK COMPLETED");
    updateCurrentChanceLabel();
    // The task interval is always 25 minutes, including after completion.
    currentTaskIntervalMinutes = kTaskIntervalMinutes;
    ui->currentTaskMinutesLbl->setText(
        QString::number(kTaskIntervalMinutes)
        );
    writeSettings();
}


void MainWindow::closeEvent(QCloseEvent *event)
{
    writeSettings();
    QMainWindow::closeEvent(event);
}

void MainWindow::onReopenLastTopicBtnClicked()
{
    if (lastOpenedTopic.isEmpty())
    {
        QMessageBox::information(this, "No topic", "No topic was opened yet.");
        return;
    }

    if (!activateWindowByTitle(lastOpenedTopic))
    {
        QMessageBox::warning(this, "Topic not found", QString("Could not find a window with title '%1'.").arg(lastOpenedTopic));
    }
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

    trackingStartedAt = QDateTime::currentDateTime();

    ui->trackingStartedAtLbl->setText(
        trackingStartedAt.toString("yyyy-MM-dd HH:mm:ss")
        );

    ui->totalTodayLbl->setText("0");
    ui->taskDoneAmountSb->setValue(0);
    ui->workoutMinutesSb->setValue(0);
    currentTaskIntervalMinutes = kTaskIntervalMinutes;
    ui->currentTaskMinutesLbl->setText(QString::number(kTaskIntervalMinutes));
    resetChanceTimer();

    QList<QPushButton*> buttons = findChildren<QPushButton*>();

    for (QPushButton *btn : std::as_const(buttons))
    {
        if (!btn->property("trackedColorButton").toBool())
            continue;

        btn->setProperty("lastClicked", QDateTime());
        btn->setProperty("lastDone", QDateTime());

        btn->setProperty("clickCount", 0);
        btn->setProperty("cumulativeSeconds", 0);
        btn->setProperty("isPaused", false);
        btn->setProperty("pauseStartedAt", QDateTime());
        btn->setProperty("pausedSeconds", 0);

        btn->setProperty("selected", false);

        updateButtonColor(
            btn,
            buttonColorReferenceTime(btn)
            );

        updateButtonStatsLabels(btn);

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

    writeSettings();
}

// *****************************************************************************************************************
// DEVELOP - DOG OWNER RATING
// *****************************************************************************************************************

void MainWindow::calculateDogOwnerRating()
{
    double walksScore =
        std::min(
            m_dogOwnerRating.amountOfTimesOut() / 3.0,
            1.0
            );

    double timeScore =
        std::min(
            m_dogOwnerRating.cumulativeTimeOut() / 120.0,
            1.0
            );

    double trainingScore =
        std::min(
            m_dogOwnerRating.trainingSessionsAmount() / 2.0,
            1.0
            );

    double finalScore =
        (
            walksScore * 0.4 +
            timeScore * 0.4 +
            trainingScore * 0.2
            ) * 100.0;
    m_dogOwnerRatingScore = finalScore;
    emit dogOwnerRatingChanged();
}

void MainWindow::amountOfTimesOutChanged(int amountOfTimesOut)
{
    m_dogOwnerRating.setAmountOfTimesOut(amountOfTimesOut);
    calculateDogOwnerRating();
}

void MainWindow::cumulativeTimeOutChanged(int cumulativeTimeOut)
{
    m_dogOwnerRating.setCumulativeTimeOut(cumulativeTimeOut);
    calculateDogOwnerRating();
}

void MainWindow::trainingSessionsAmountChanged(int trainingSessionsAmount)
{
    m_dogOwnerRating.setTrainingSessionsAmount(trainingSessionsAmount);
    calculateDogOwnerRating();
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

    maxButtonWidth += 34;
    maxButtonHeight += 20;

    const int columnGap = 32;

    QWidget *studyButtonsContainer = new QWidget(ui->productionViewContainer);
    studyButtonsContainer->setObjectName("studyButtonsContainer");
    int titleHeight =
        QLabel("Priority 1").sizeHint().height();

    const int buttonSpacing = 10;
    const int maxButtons = 10;

    const int containerHeight =
        titleHeight
        + maxButtons * maxButtonHeight
        + maxButtons * buttonSpacing;

    studyButtonsContainer->setGeometry(
        20,
        20,
        1720,
        containerHeight
        );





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
        btn->setProperty("priority", button.priority);
        btn->setProperty("appTitle", button.appTitle);
        btn->setProperty("originalIndex", studyButtonIndex);
        btn->setProperty("clickCount", 0);
        btn->setProperty("cumulativeSeconds", 0);

        updateButtonStatsLabels(btn);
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
        int clickCount = settings.value(prefix + "clickCount", 0).toInt();
        qint64 cumulativeSeconds = settings.value(prefix + "cumulativeSeconds", 0).toLongLong();
        bool isPaused = settings.value(prefix + "isPaused", false).toBool();
        QDateTime pauseStartedAt = settings.value(prefix + "pauseStartedAt").toDateTime();
        qint64 pausedSeconds = settings.value(prefix + "pausedSeconds", 0).toLongLong();

        btn->setProperty("clickCount", clickCount);
        btn->setProperty("cumulativeSeconds", cumulativeSeconds);
        btn->setProperty("isPaused", isPaused);
        btn->setProperty("pauseStartedAt", pauseStartedAt);
        btn->setProperty("pausedSeconds", pausedSeconds);

        bool isActiveButton = progressIsBeingTracked && !activeStudyButtonName.isEmpty() && btn->objectName() == activeStudyButtonName && lastClicked.isValid();
        btn->setProperty("selected", isActiveButton);

        if (!isActiveButton)
        {
            btn->setProperty("isPaused", false);
            btn->setProperty("pauseStartedAt", QDateTime());
            btn->setProperty("pausedSeconds", 0);
        }

        if (isActiveButton)
            restoredActiveStudyButton = true;

        if (lastClicked.isValid())
            btn->setProperty("lastClicked", lastClicked);

        if (lastDone.isValid())
            btn->setProperty("lastDone", lastDone);

        updateButtonColor(btn, buttonColorReferenceTime(btn));
        updateButtonStatsLabels(btn);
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
}

void MainWindow::handleStudyButtonClicked(QPushButton *btn)
{
    if (ui->casualModeCb->isChecked())
    {
        QString appTitle = btn->property("appTitle").toString();
        QString instanceName = btn->objectName();

        if (!appTitle.isEmpty())
        {
            if (appTitle == "Chrome")
                activateWindowByTitle(instanceName);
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
        QDateTime lastClicked = previousSelectedButton->property("lastClicked").toDateTime();

        if (lastClicked.isValid())
        {
            QDateTime lastDone = QDateTime::currentDateTime();
            previousSelectedButton->setProperty("lastDone", lastDone);

            qint64 pausedSeconds = previousSelectedButton->property("pausedSeconds").toLongLong();
            bool isPaused = previousSelectedButton->property("isPaused").toBool();
            QDateTime pauseStartedAt = previousSelectedButton->property("pauseStartedAt").toDateTime();

            if (isPaused && pauseStartedAt.isValid())
            {
                qint64 finalPausedSeconds = pauseStartedAt.secsTo(lastDone);
                if (finalPausedSeconds < 0) finalPausedSeconds = 0;
                pausedSeconds += finalPausedSeconds;
            }

            qint64 elapsedSeconds = lastClicked.secsTo(lastDone) - pausedSeconds;
            if (elapsedSeconds < 0) elapsedSeconds = 0;

            qint64 cumulativeSeconds = previousSelectedButton->property("cumulativeSeconds").toLongLong();
            cumulativeSeconds += elapsedSeconds;
            previousSelectedButton->setProperty("cumulativeSeconds", cumulativeSeconds);
            previousSelectedButton->setProperty("isPaused", false);
            previousSelectedButton->setProperty("pauseStartedAt", QDateTime());
            previousSelectedButton->setProperty("pausedSeconds", 0);
        }

        previousSelectedButton->setProperty("selected", false);
    }

    for (QPushButton *otherBtn : std::as_const(buttons))
    {
        if (!otherBtn->property("trackedColorButton").toBool())
            continue;

        otherBtn->setProperty("selected", false);
        updateButtonColor(otherBtn, buttonColorReferenceTime(otherBtn));
        updateButtonStatsLabels(otherBtn);
    }

    btn->setProperty("selected", true);
    // checkTaskWithChance();

    QDateTime now = QDateTime::currentDateTime();
    btn->setProperty("lastClicked", now);
    btn->setProperty("isPaused", false);
    btn->setProperty("pauseStartedAt", QDateTime());
    btn->setProperty("pausedSeconds", 0);

    progressIsBeingTracked = true;

    int clickCount = btn->property("clickCount").toInt();
    btn->setProperty("clickCount", clickCount + 1);

    updateButtonColor(btn, buttonColorReferenceTime(btn));
    updateButtonStatsLabels(btn);

    writeSettings();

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
    QString instanceName = btn->objectName();

    if (!appTitle.isEmpty())
    {
        if (appTitle == "Chrome")
            activateWindowByTitle(instanceName);
    }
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
    selectedButton->setProperty("isPaused", false);
    selectedButton->setProperty("pauseStartedAt", QDateTime());
    selectedButton->setProperty("pausedSeconds", 0);

    progressIsBeingTracked = false;

    writeSettings();

    qDebug() << "Tracking undone for:" << selectedButton->objectName();
}
