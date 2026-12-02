#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QDateTime>
#include <QMainWindow>
#include <QMap>
#include <QPushButton>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QPointer>
#include <QVBoxLayout>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QRandomGenerator>
#include <QJsonObject>
#include <functional>

class QNetworkAccessManager;
class ChromeBridge;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;
class QTextEdit;
class QUrl;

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

private:
    // CHECK maybe missing this? QAction * quitAction;
    Ui::MainWindow *ui;

    QTimer timer;

    QSystemTrayIcon *trayIcon = nullptr;

    QMap<int, QVBoxLayout*> priorityLayouts;

    bool activateWindowByTitle(const QString &target);
    void handleWindowButton(QPushButton *btn, const QString &target);
    bool captureChromeTopic(const QString &topic, bool closeWindow);
    bool openChromeTopic(QPushButton *button, bool onlyIfSaved = false);
    bool openKindleTopic(QPushButton *button);
    void closeKindleBook();
    void editTopicCover(int row);
    QPointer<QTimer> kindleTimer;
    QPointer<QLabel> kindleOverlay;
    bool chromeRequest(const QJsonObject &command, QJsonObject &result,
                       const std::function<bool()> &prepare = {});
    bool isValidChromeSnapshot(const QJsonObject &snapshot) const;
    ChromeBridge *chromeBridge = nullptr;
    QString activeChromeTopic;
    bool chromeBusy = false;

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
    QStringList studyButtonOrder() const;
    void reorderStudyButtons(const QStringList &order);
    void saveStudyButtonOrder();

    void handleStudyButtonClicked(QPushButton *btn);

    QDateTime trackingStartedAt;

    QDateTime buttonColorReferenceTime(QPushButton *btn) const;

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
    QJsonObject appStateSnapshot() const;
    QJsonObject cloudSnapshot() const;
    bool isValidAppState(const QJsonObject &state) const;
    bool applyAppState(const QJsonObject &state);
    void setupCloudSyncControls();
    void setupTopicDetailsView();
    void refreshTopicDetailsTable();
    void updateTopicDetailsFilter();
    bool applyPendingTopicEdits();
    QJsonObject topicDetailsFromTable() const;
    bool isValidTopicDetails(const QJsonObject &details) const;
    void applyTopicDetails(const QJsonObject &details);
    bool syncTopicsWithSupabase(bool save, bool automatic = false);
    bool startCloudAuthentication(bool save, const QJsonObject &snapshot,
                                  const QUrl &baseUrl, const QByteArray &apiKey);
    bool requestSupabasePassword(bool save, const QJsonObject &snapshot,
                                 const QUrl &baseUrl, const QByteArray &apiKey);
    void authenticateSupabase(bool refresh, const QJsonObject &credentials, bool save,
                              const QJsonObject &snapshot, const QUrl &baseUrl,
                              const QByteArray &apiKey);
    void finishTopicSync(bool save, const QString &accessToken, const QString &userId,
                         const QJsonObject &snapshot, const QUrl &baseUrl,
                         const QByteArray &apiKey);
    void saveCloudSnapshot(const QString &accessToken, const QString &userId,
                           const QJsonObject &snapshot, const QJsonObject &expected,
                           const QUrl &baseUrl,
                           const QByteArray &apiKey);
    void setCloudSyncBusy(bool busy);
    QByteArray localSyncFingerprint() const;
    void rememberSyncFingerprint(const QUrl &baseUrl, const QString &userId, const QByteArray &fingerprint);

    QNetworkAccessManager *networkManager = nullptr;
    QTableWidget *topicDetailsTable = nullptr;
    QLineEdit *topicNameFilter = nullptr;
    QComboBox *topicPriorityFilter = nullptr;
    QTextEdit *topicPrioritySummary = nullptr;
    QPushButton *saveAllToCloudButton = nullptr;
    QPushButton *loadAllFromCloudButton = nullptr;
    QJsonObject loadedTopicDetails;
    bool topicDetailsLoaded = false;
    bool topicEditPending = false;
    QString topicDetailsUserId;
    bool syncBusy = false;
    bool automaticSync = false;
    bool closeAfterSync = false;
    bool allowClose = false;
    bool cloudBaselineValid = false;
    QJsonObject cloudBaseline;
    QString cloudBaselineUserId;
    QString cloudBaselineProject;
    QByteArray pendingLocalFingerprint;
    QJsonObject pendingSyncSnapshot;
    QString authProject;
    QString authUserId;
    QByteArray refreshToken;
    QString accessToken;
    QDateTime accessTokenExpiry;

    QPushButton *getSelectedStudyButton() const;


};

#endif // MAINWINDOW_H