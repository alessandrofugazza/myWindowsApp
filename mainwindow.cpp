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
#include <QSignalBlocker>
#include <QPainter>
#include <QPaintEvent>
#include <cmath>

#define NOMINMAX
#include <windows.h>
#include "Models/dogownerrating.h"

namespace {
constexpr int kTaskIntervalMinutes = 25;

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

    connect(ui->saveTopicsToCloudBtn, &QPushButton::clicked, this,
           [this]() { syncTopicsWithSupabase(true); });
    connect(ui->loadTopicsFromCloudBtn, &QPushButton::clicked, this,
           [this]() { syncTopicsWithSupabase(false); });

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

    restoreStudyButtonSettings();

    restoreIncompleteTopics();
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

    QPushButton *topic = findChild<QPushButton *>(lastOpenedTopic);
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

        if (lastClicked.isValid())
            btn->setProperty("lastClicked", lastClicked);

        if (lastDone.isValid())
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
}

void MainWindow::handleStudyButtonClicked(QPushButton *btn)
{
    loadTopicNotes(btn->objectName());
    if (ui->casualModeCb->isChecked())
    {
        QString appTitle = btn->property("appTitle").toString();
        QString instanceName = btn->property("displayName").toString();

        if (!appTitle.isEmpty())
        {
            if (appTitle == "Chrome" && activateWindowByTitle(instanceName))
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
    QString instanceName = btn->property("displayName").toString();

    if (!appTitle.isEmpty())
    {
        if (appTitle == "Chrome" && activateWindowByTitle(instanceName))
            lastOpenedTopic = btn->objectName();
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

void MainWindow::setupTopicDetailsView()
{
    auto *view = new QWidget(ui->viewsStack);
    view->setObjectName("topicDetailsView");
    auto *viewLayout = new QVBoxLayout(view);
    auto *group = new QGroupBox("Topic details", view);
    auto *layout = new QVBoxLayout(group);
    layout->addWidget(new QLabel("Load from the cloud first. Double-click a name or priority to edit it, "
                                 "then save to the cloud.", group));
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
    topicDetailsTable->setColumnCount(2);
    topicDetailsTable->setHorizontalHeaderLabels({"Name", "Priority"});
    topicDetailsTable->verticalHeader()->hide();
    topicDetailsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    topicDetailsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    topicDetailsTable->horizontalHeader()->setSectionsClickable(false);
    topicDetailsTable->setColumnWidth(1, 80);
    topicDetailsTable->setMaximumWidth(440);
    topicDetailsTable->setItemDelegateForColumn(1, new PriorityDelegate(topicDetailsTable));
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
    auto *buttons = new QHBoxLayout;
    loadTopicDetailsButton = new QPushButton("Load topic details", group);
    saveTopicDetailsButton = new QPushButton("Save topic details", group);
    buttons->addWidget(loadTopicDetailsButton);
    buttons->addWidget(saveTopicDetailsButton);
    buttons->addStretch();
    layout->addLayout(buttons);
    viewLayout->addWidget(group);
    ui->viewsStack->addWidget(view);
    auto *action = ui->menuOptions->addAction("Edit Topics");
    action->setObjectName("actionEditTopics");
    connect(action, &QAction::triggered, this, [this, view]() {
        ui->viewsStack->setCurrentWidget(view);
    });
    connect(loadTopicDetailsButton, &QPushButton::clicked, this,
            [this]() { syncTopicsWithSupabase(false, true); });
    connect(saveTopicDetailsButton, &QPushButton::clicked, this,
            [this]() { syncTopicsWithSupabase(true, true); });
    connect(topicNameFilter, &QLineEdit::textChanged, this, &MainWindow::updateTopicDetailsFilter);
    connect(topicPriorityFilter, &QComboBox::currentIndexChanged, this, &MainWindow::updateTopicDetailsFilter);
    connect(topicDetailsTable, &QTableWidget::itemChanged, this, &MainWindow::updateTopicDetailsFilter);
    refreshTopicDetailsTable();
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

QJsonObject MainWindow::topicDetailsFromTable() const
{
    QJsonObject details = loadedTopicDetails;
    QSet<QString> names;
    for (int row = 0; row < topicDetailsTable->rowCount(); ++row)
    {
        QTableWidgetItem *item = topicDetailsTable->item(row, 0);
        QTableWidgetItem *priority = topicDetailsTable->item(row, 1);
        if (!item || !priority)
            return {};
        const QString name = item->text().trimmed();
        if (name.isEmpty() || names.contains(name.toCaseFolded()))
            return {};
        names.insert(name.toCaseFolded());
        details.insert(item->data(Qt::UserRole).toString(),
                       QJsonObject{{"name", name}, {"priority", priority->data(Qt::EditRole).toInt()}});
    }
    return details;
}

void MainWindow::applyTopicDetails(const QJsonObject &details)
{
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
        topics.insert(name, topic);
    }
    return topics;
}

void MainWindow::syncTopicsWithSupabase(bool save, bool details)
{
    if (ui->devModeCheckBox->isChecked())
    {
        QMessageBox::warning(this, "Cloud sync", "Disable dev mode before saving or loading topics.");
        return;
    }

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
                return;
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
        return;
    }

    if (details && save && !topicDetailsLoaded)
    {
        QMessageBox::warning(this, "Topic details", "Load topic details for this account before saving.");
        return;
    }
    const QJsonObject snapshot = details && save ? topicDetailsFromTable()
                                                : details ? QJsonObject() : topicSnapshot();
    if (details && save && snapshot.isEmpty())
    {
        QMessageBox::warning(this, "Topic details", "Each topic needs a unique, non-empty name.");
        return;
    }
    const QString warning = details
        ? (save ? "Replace the cloud topic names and priorities with these edits?"
                : "Discard topic detail edits and load names and priorities from the cloud?")
        : (save ? "Replace the saved cloud snapshot with the current notes and incomplete statuses?"
                : "Replace local notes and incomplete statuses with the saved cloud snapshot?");
    if (QMessageBox::question(this, "Cloud sync", warning,
                              QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
        != QMessageBox::Yes)
        return;

    bool ok = false;
    const QString email = QInputDialog::getText(this, "Supabase sign in", "Email:",
                                                QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok)
        return;
    if (email.isEmpty())
    {
        QMessageBox::warning(this, "Supabase sign in", "Enter an email address.");
        return;
    }
    const QString password = QInputDialog::getText(this, "Supabase sign in", "Password:",
                                                   QLineEdit::Password, QString(), &ok);
    if (!ok)
        return;
    if (password.isEmpty())
    {
        QMessageBox::warning(this, "Supabase sign in", "Enter a password.");
        return;
    }

    if (!details)
    {
        QSettings settings;
        settings.sync();
        if (settings.status() != QSettings::NoError)
        {
            QMessageBox::warning(this, "Cloud sync", "Local settings could not be read or saved.");
            return;
        }
    }
    ui->saveTopicsToCloudBtn->setEnabled(false);
    ui->loadTopicsFromCloudBtn->setEnabled(false);
    saveTopicDetailsButton->setEnabled(false);
    loadTopicDetailsButton->setEnabled(false);
    topicDetailsTable->setEnabled(false);
    QUrl url = baseUrl;
    url.setPath("/auth/v1/token");
    QUrlQuery query;
    query.addQueryItem("grant_type", "password");
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setRawHeader("apikey", apiKey);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    const QJsonObject credentials{{"email", email}, {"password", password}};
    QNetworkReply *reply = networkManager->post(request, QJsonDocument(credentials).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, save, snapshot, baseUrl, apiKey, details]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString error = reply->errorString();
        const bool succeeded = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        reply->deleteLater();
        const QJsonDocument document = QJsonDocument::fromJson(body);
        const QJsonObject auth = document.object();
        const QString token = auth.value("access_token").toString();
        const QString userId = auth.value("user").toObject().value("id").toString();
        if (!succeeded || token.isEmpty() || userId.isEmpty())
        {
            ui->saveTopicsToCloudBtn->setEnabled(true);
            ui->loadTopicsFromCloudBtn->setEnabled(true);
            saveTopicDetailsButton->setEnabled(true);
            loadTopicDetailsButton->setEnabled(true);
            topicDetailsTable->setEnabled(true);
            QMessageBox::warning(this, "Supabase sign in",
                                 succeeded ? "The sign-in response was invalid."
                                           : QString("Sign in failed (HTTP %1): %2").arg(status).arg(error));
            return;
        }
        if (details && save && userId != topicDetailsUserId)
        {
            ui->saveTopicsToCloudBtn->setEnabled(true);
            ui->loadTopicsFromCloudBtn->setEnabled(true);
            saveTopicDetailsButton->setEnabled(true);
            loadTopicDetailsButton->setEnabled(true);
            topicDetailsTable->setEnabled(true);
            QMessageBox::warning(this, "Topic details", "Load topic details for this account before saving.");
            return;
        }
        finishTopicSync(save, token, userId, snapshot, baseUrl, apiKey, details);
    });
}

void MainWindow::finishTopicSync(bool save, const QString &accessToken, const QString &userId,
                                 const QJsonObject &snapshot, const QUrl &baseUrl,
                                 const QByteArray &apiKey, bool details)
{
    QUrl url(baseUrl);
    url.setPath(details ? "/rest/v1/mywindowsapp_topic_details"
                        : "/rest/v1/mywindowsapp_topic_snapshots");
    QUrlQuery query;
    if (save)
        query.addQueryItem("on_conflict", "user_id");
    else
    {
        query.addQueryItem("select", "topics");
        query.addQueryItem("user_id", "eq." + userId);
    }
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setRawHeader("apikey", apiKey);
    request.setRawHeader("Authorization", "Bearer " + accessToken.toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);

    QNetworkReply *reply;
    if (save)
    {
        request.setRawHeader("Prefer", "resolution=merge-duplicates,return=minimal");
        const QJsonObject row{{"user_id", userId}, {"topics", snapshot}};
        reply = networkManager->post(request, QJsonDocument(row).toJson());
    }
    else
    {
        reply = networkManager->get(request);
    }

    connect(reply, &QNetworkReply::finished, this, [this, reply, save, snapshot, details, userId]() {
        ui->saveTopicsToCloudBtn->setEnabled(true);
        ui->loadTopicsFromCloudBtn->setEnabled(true);
        saveTopicDetailsButton->setEnabled(true);
        loadTopicDetailsButton->setEnabled(true);
        topicDetailsTable->setEnabled(true);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString error = reply->errorString();
        const bool succeeded = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        reply->deleteLater();
        if (!succeeded)
        {
            QMessageBox::warning(this, "Cloud sync",
                                 QString("Cloud %1 failed (HTTP %2): %3")
                                     .arg(save ? "save" : "load").arg(status).arg(error));
            return;
        }
        if (save)
        {
            if (details)
            {
                loadedTopicDetails = snapshot;
                applyTopicDetails(snapshot);
                QMessageBox::information(this, "Topic details", "Topic names and priorities saved.");
                return;
            }
            QMessageBox::information(this, "Cloud sync",
                                     "Topic snapshot saved. Changes made during the request were not included.");
            return;
        }
        if (ui->devModeCheckBox->isChecked() || (!details && topicSnapshot() != snapshot))
        {
            QMessageBox::warning(this, "Cloud sync",
                                 "Local topics changed during the request. Nothing was loaded; try again.");
            return;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isArray())
        {
            QMessageBox::warning(this, "Cloud sync", "The cloud response was invalid. Nothing was loaded.");
            return;
        }
        const QJsonArray rows = document.array();
        if (rows.isEmpty())
        {
            if (details)
            {
                loadedTopicDetails = {};
                topicDetailsLoaded = true;
                topicDetailsUserId = userId;
                applyTopicDetails({});
                QMessageBox::information(this, "Topic details",
                                         "No saved topic details exist. Edit the defaults and save them.");
                return;
            }
            QMessageBox::information(this, "Cloud sync", "No cloud snapshot exists for this account.");
            return;
        }
        if (rows.size() != 1 || !rows.first().isObject()
            || !rows.first().toObject().value("topics").isObject())
        {
            QMessageBox::warning(this, "Cloud sync", "The cloud snapshot was invalid. Nothing was loaded.");
            return;
        }
        const QJsonObject topics = rows.first().toObject().value("topics").toObject();
        if (details)
        {
            for (auto it = topics.constBegin(); it != topics.constEnd(); ++it)
            {
                const QJsonObject detail = it.value().toObject();
                const QJsonValue name = detail.value("name");
                const QJsonValue priority = detail.value("priority");
                if (!it.value().isObject() || !name.isString() || name.toString().trimmed().isEmpty()
                    || !priority.isDouble() || priority.toDouble() != priority.toInt()
                    || priority.toInt() < 1 || priority.toInt() > 99)
                {
                    QMessageBox::warning(this, "Topic details", "The cloud topic details are invalid. Nothing was loaded.");
                    return;
                }
            }
            loadedTopicDetails = topics;
            topicDetailsLoaded = true;
            topicDetailsUserId = userId;
            applyTopicDetails(topics);
            QMessageBox::information(this, "Topic details", "Topic names and priorities loaded.");
            return;
        }
        for (auto it = topics.constBegin(); it != topics.constEnd(); ++it)
        {
            if (!it.value().isObject() || !it.value().toObject().value("notes").isString()
                || !it.value().toObject().value("incomplete").isBool())
            {
                QMessageBox::warning(this, "Cloud sync", "The cloud snapshot was invalid. Nothing was loaded.");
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
            incomplete.removeAll(btn->objectName());
            if (isIncomplete)
                incomplete.append(btn->objectName());
            btn->setProperty("incomplete", isIncomplete);
            btn->setProperty("hasTopicNotes", !notes.trimmed().isEmpty());
            updateButtonColor(btn, buttonColorReferenceTime(btn));
        }
        settings.setValue("incompleteTopics", incomplete);
        settings.sync();
        if (!currentNotesTopic.isEmpty())
            loadTopicNotes(currentNotesTopic);
        updateIncompleteTopicsList();
        if (settings.status() != QSettings::NoError)
            QMessageBox::warning(this, "Cloud sync", "Topics were loaded, but could not be saved to local settings.");
        else
            QMessageBox::information(this, "Cloud sync", "Topic snapshot loaded.");
    });
}