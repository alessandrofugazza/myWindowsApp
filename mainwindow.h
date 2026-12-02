#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QDateTime>
#include <QMainWindow>
#include <QMap>
#include <QPushButton>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QRandomGenerator>
#include <QJsonObject>

class QNetworkAccessManager;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QTableWidget;
class QUrl;

// DEVELOP
#include "Models/dogownerrating.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    // CHECK poosibly missing Qsize sizehint?

protected:
    bool event(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool nativeEvent(
        const QByteArray &eventType,
        void *message,
        qintptr *result
        ) override;


private slots:
    void trayIconActivated(QSystemTrayIcon::ActivationReason reason);
    void onTaskIsDoneBtnClicked();
    void onReopenLastTopicBtnClicked();
    void onResetTopicsBtnClicked();
    void onUndoBtnClicked();

    // develop

    void calculateDogOwnerRating();
    void amountOfTimesOutChanged(int amountOfTimesOut);
    void cumulativeTimeOutChanged(int cumulativeTimeOut);
    void trainingSessionsAmountChanged(int trainingSessionsAmount);
    // void didTrainingChanged(bool didTraining);

signals:
    void dogOwnerRatingChanged();

private:
    // CHECK maybe missing this? QAction * quitAction;
    Ui::MainWindow *ui;

    QTimer timer;

    QSystemTrayIcon *trayIcon = nullptr;

    QMap<int, QVBoxLayout*> priorityLayouts;

    bool activateWindowByTitle(const QString &target);
    void handleWindowButton(QPushButton *btn, const QString &target);

    void readSettings();
    void writeSettings();

    void updateButtonColor(QPushButton *btn, QDateTime clickedTime);

    QElapsedTimer chanceTimer;
    QDateTime chanceStartTime;
    QDateTime moveTopicChanceStartTime;

    void resetMoveTopicChanceTimer();
    double currentMoveTopicChance() const;
    void updateMoveTopicChanceLabel();


    double calculateCurrentTaskChance() const;
    void resetChanceTimer();
    void checkTaskWithChance();
    void updateCurrentChanceLabel();
    void doTaskTriggeredStuff();
    QString lastOpenedTopic;
    bool taskIsTriggered = false;

    static constexpr int FINISH_HOTKEY_ID = 1;
    static constexpr int PAUSE_HOTKEY_ID = 2;

    // POLISH silly logic
    static constexpr int baseTaskMinutes = 20;

    QPushButton *selectedStudyButton = nullptr;

    bool progressIsBeingTracked = false;

    void setupStudyButtons();

    void restoreStudyButtonSettings();

    void handleStudyButtonClicked(QPushButton *btn);

    QDateTime trackingStartedAt;

    QDateTime buttonColorReferenceTime(QPushButton *btn) const;

    // develop
    DogOwnerRating m_dogOwnerRating;
    double m_dogOwnerRatingScore;
    int m_amountOfTimesOut;
    int m_cumulativeTimeOut;
    int m_trainingSessionsAmount;
    // bool m_didTraining;

    int currentTaskIntervalMinutes = baseTaskMinutes;
    void onStudyIsDoneBtnClicked();
    void finishCurrentStudy();

    QString currentNotesTopic;

    void loadTopicNotes(const QString &topicName);
    void saveTopicNotes();

    void toggleTopicIncomplete();
    void setTopicIncomplete(QPushButton *btn, bool incomplete);
    void updateIncompleteTopicsList();
    void restoreIncompleteTopics();
    void saveIncompleteTopics();
    QJsonObject topicSnapshot() const;
    void setupTopicDetailsView();
    void refreshTopicDetailsTable();
    void updateTopicDetailsFilter();
    QJsonObject topicDetailsFromTable() const;
    void applyTopicDetails(const QJsonObject &details);
    void syncTopicsWithSupabase(bool save, bool details = false);
    void finishTopicSync(bool save, const QString &accessToken, const QString &userId,
                         const QJsonObject &snapshot, const QUrl &baseUrl,
                         const QByteArray &apiKey, bool details);

    QNetworkAccessManager *networkManager = nullptr;
    QTableWidget *topicDetailsTable = nullptr;
    QLineEdit *topicNameFilter = nullptr;
    QComboBox *topicPriorityFilter = nullptr;
    QPlainTextEdit *topicPrioritySummary = nullptr;
    QPushButton *saveTopicDetailsButton = nullptr;
    QPushButton *loadTopicDetailsButton = nullptr;
    QJsonObject loadedTopicDetails;
    bool topicDetailsLoaded = false;
    QString topicDetailsUserId;

    QPushButton *getSelectedStudyButton() const;


};

#endif // MAINWINDOW_H