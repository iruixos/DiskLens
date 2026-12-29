// Included only by the temporary desktop built in upgrade_pilot.py.
#include "update_view.hpp"
#include <QAbstractItemView>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTimer>
#include <QVariantAnimation>
#include <iostream>

static void insist(bool condition,const char *message) {
    if (!condition) {
        std::cerr<<"Pilot assertion: "<<message<<std::endl;
        std::_Exit(85);
    }
}

static void capture(QWidget *widget,const char *name,QRect area=QRect(0,0,-1,-1)) {
    if (qEnvironmentVariableIsEmpty("PILOT_SHOTS")) return;
    QBuffer data;
    insist(data.open(QIODevice::WriteOnly) && widget->grab(area).save(&data,"PNG"),"capture failed");
    std::cout<<"PNG "<<name<<" "<<data.data().toBase64().constData()<<std::endl;
}

static void driveUpdates(lens::Window &window) {
    const auto action=qEnvironmentVariable("PILOT_ACTION");
    const auto expected=qEnvironmentVariable("PILOT_EXPECT");
    const int revision=qEnvironmentVariableIntValue("PILOT_REVISION");
    const auto expectedBuild=expected+(revision>1?QString(" r%1").arg(revision):QString());
    const bool installed=expected==lens::version && revision==lens::packageRevision;
    auto button=static_cast<lens::VersionButton*>(window.findChild<QAbstractButton*>("disklensVersion"));
    auto timer=new QTimer(&window);
    QElapsedTimer watch;
    watch.start();
    const QSize dashboard(action=="defer"?1280:840,680);
    window.resize(dashboard);
    const auto base=button->sizeHint();
    auto obstacle=new QDialog(&window);
    if (action=="blocked") obstacle->open();
    if (action=="minimized") window.showMinimized();
    QObject::connect(timer,&QTimer::timeout,&window,[=,&window,step=0,observed=false]() mutable {
        auto dialog=window.findChild<QDialog*>("disklensUpdates");
        auto result=window.findChild<QDialog*>("updateResult");
        auto description=window.findChild<QLabel*>("updateDescription");
        if (watch.elapsed()>18500) {
            std::cerr<<"Timeout "<<action.toStdString()<<" step "<<step<<" "
                     <<(description?description->text().toStdString():"no dialog")<<std::endl;
            std::_Exit(86);
        }
        if (watch.elapsed()<180) return;
        auto done=[&](const char *what) {
            std::cout<<what<<" "<<lens::version<<std::endl;
            timer->stop();
            QCoreApplication::quit();
        };
        auto fits=[&](QDialog *box) {
            insist(box->isModal() && box->width()<=window.width() && box->height()<=window.height(),"dialog bounds");
            insist(window.size()==dashboard && button->height()==base.height(),"dashboard shifted");
        };
        if (result && result->isVisible()) {
            fits(result);
            insist(!dialog->isVisible(),"two result dialogs");
            insist(window.findChild<QPushButton*>("scan")->isEnabled(),"restart did not return to Ready");
            insist(!window.findChild<QCheckBox*>("external")->isChecked(),"external drives enabled");
            insist(!window.findChild<QPushButton*>("admin")->isChecked(),"admin mode restored");
            auto heading=result->findChild<QLabel*>("updateResultTitle")->text();
            insist(heading.contains(lens::version),"missing installed version");
            auto notes=result->findChild<QTextBrowser*>("releaseNotes");
            if (action=="rollback") {
                insist(!notes && result->findChild<QLabel*>("updateResultDetail")->text().contains("restored"),
                       "missing rollback notice");
                return done("RESTORED");
            }
            insist(installed && heading.contains(expectedBuild+" installed"),"wrong installed version");
            QFile entry(QCoreApplication::applicationDirPath()+"/../updates/changes.md");
            insist(entry.open(QIODevice::ReadOnly),"missing bundled notes");
            QTextDocument changelog;
            changelog.setMarkdown(QString::fromUtf8(entry.readAll()),QTextDocument::MarkdownNoHTML);
            insist(notes && !notes->toPlainText().isEmpty() && notes->toPlainText()==changelog.toPlainText(),
                   "different release notes");
            if (qEnvironmentVariableIntValue("PILOT_LONG"))
                insist(notes->verticalScrollBar()->maximum()>0,"notes cannot scroll");
            insist(notes->verticalScrollBar()->value()==0,"notes should open at the top");
            insist(!notes->openExternalLinks() && !notes->openLinks(),"links enabled");
            capture(result,"update-installed");
            result->findChild<QPushButton*>("closeUpdateResult")->click();
            return done("UPDATED");
        }
        if (step==20 || installed) return;
        if (action=="idle") {
            if (watch.elapsed()<3400) return;
            insist(!dialog->isVisible() && !window.findChild<QTimer*>("updateStartup")->isActive() &&
                   !window.findChild<QTimer*>("updatePeriodic")->isActive(),"manual setting ignored");
            return done("QUIET");
        }
        if (action=="linked" && step==0) {
            button->click();
            ++step;
            return;
        }
        if (action=="manual" && step==0) {
            button->click();
            ++step;
            return;
        }
        if (!dialog) return;
        auto named=[dialog](const char *name){return dialog->findChild<QPushButton*>(name);};
        auto automatic=dialog->findChild<QCheckBox*>("automaticUpdates");
        auto preview=dialog->findChild<QCheckBox*>("includePrereleases");
        auto cadence=dialog->findChild<QComboBox*>("updateInterval");
        auto periodic=window.findChild<QTimer*>("updatePeriodic");
        if (dialog->isVisible()) fits(dialog);
        if (action=="linked") {
            auto hold=dialog->findChild<QCheckBox*>("keepVersion");
            auto pause=dialog->findChild<QComboBox*>("pauseChecks");
            if (!hold->isVisible() || !hold->isEnabled()) return;
            insist(pause->isVisible() && automatic->isChecked() && cadence->currentData()==12,
                   "did not adopt the shared schedule");
            insist(!periodic->isActive() && !window.findChild<QTimer*>("updateStartup")->isActive(),
                   "another scheduler is active");
            if (step==1) {
                insist(!preview->isChecked() && !hold->isChecked(), "wrong initial choices");
                preview->click();
            } else if (step==2) {
                insist(preview->isChecked(), "channel was lost");
                hold->click();
            } else if (step==3) {
                insist(hold->isChecked() && !named("checkUpdates")->isEnabled(), "version hold ignored");
                int index=pause->findData("week");
                insist(index>0, "missing pause");
                pause->setCurrentIndex(index);
                pause->activated(index);
            } else if (pause->findData("resume")>0) {
                insist(preview->isChecked() && hold->isChecked(), "pause reset choices");
                return done("SHARED");
            } else return;
            ++step;
            return;
        }
        auto progress=dialog->findChild<QProgressBar*>("updateProgress");
        auto pulse=button->findChild<QVariantAnimation*>("updatePulse");
        if (!progress->isHidden()) {
            const int percent=progress->value();
            const auto label=QString("DiskLens %1 %2… (%3%)").arg(expectedBuild,
                percent==100?"verifying":"downloading").arg(percent);
            insist(button->text()==label && button->accessibleName().contains(label) &&
                   button->toolTip().contains(label),"footer disagrees with download");
            insist(description->text().contains(QString("(%1%)").arg(percent)) &&
                   dialog->findChild<QLabel*>("updateTitle")->text().contains(expectedBuild),"wrong progress in dialog");
            insist(!named("installUpdate")->isVisible() && pulse->state()==QAbstractAnimation::Stopped,
                   "early install action");
            if (!observed && percent>=20 && percent<100 &&
                    (action=="defer" || action=="install" || action=="pick-later" || action=="interrupted")) {
                if (action=="install") insist(!dialog->isVisible(),"background download took focus");
                else {
                    if (action=="defer") capture(dialog,"update-progress");
                    named("dismissUpdates")->click();
                }
                insist(!dialog->isVisible() && window.size()==dashboard && button->isEnabled() &&
                       button->height()==base.height(),"downloading changed dashboard");
                insist(dashboard.width()>840?button->width()>=button->fontMetrics().horizontalAdvance(label):
                       button->width()==base.width(),"footer width");
                const auto y=button->mapTo(&window,QPoint()).y()-6;
                if (action!="interrupted")
                    capture(&window,action=="defer"?"update-footer":action=="install"?"update-footer-compact":
                            "update-footer-downgrade",QRect(0,y,window.width(),window.height()-y));
                button->click();
                insist(dialog->isVisible() && progress->isVisible() && progress->value()==percent,
                       "version click lost download");
                if (action=="install") named("dismissUpdates")->click();
                observed=true;
            }
        } else {
            insist(button->text()=="DiskLens "+QString(lens::version) && button->sizeHint()==base,
                   "stale download status");
        }
        if (action=="manual") {
            insist(named("openReleases")->isVisible() && !named("checkUpdates")->isVisible() &&
                   !automatic->isVisible(),"missing manual fallback");
            return done("MANUAL");
        }
        if (action=="choose" || action=="enroll") {
            if (!step && !dialog->isVisible()) return;
            if (!step) {
                insist(!automatic->isChecked() && !preview->isChecked() && cadence->currentData()==6,"defaults");
                insist(named("manualUpdates")->isVisible(),"no consent prompt");
                capture(dialog,"update-choice");
                if (action=="enroll") {
                    preview->click();
                    cadence->setCurrentIndex(cadence->findData(12));
                }
                named(action=="enroll"?"enableUpdates":"manualUpdates")->click();
                ++step;
            } else if (!dialog->isVisible()) {
                if (action=="enroll") {
                    if (!periodic->isActive()) return;
                    insist(periodic->interval()==12*3600000,"no startup check after consent");
                }
                return done("CHOICE");
            }
            return;
        }
        if (action=="manual-offline" || action=="throttled") {
            if (!step && action=="manual-offline") {
                button->click();
                named("checkUpdates")->click();
                ++step;
                return;
            }
            if (!named("checkUpdates")->isEnabled()) return;
            if (action=="manual-offline") {
                insist(dialog->isVisible() && !periodic->isActive() && named("checkUpdates")->text()=="Try again" &&
                       description->text().contains("reach GitHub"),"manual update retried or hid failure");
            } else {
                if (!periodic->isActive()) return;
                insist(!dialog->isVisible() && periodic->interval()==6*3600000 &&
                       description->text().contains("limiting"),"rate limit must not trigger offline retries");
            }
            return done("HANDLED");
        }
        if (action=="offline" || action=="recover" || action=="disable" ||
            action=="startup-only" || action=="manual-retry") {
            if (!named("checkUpdates")->isEnabled() || periodic->interval()==1) return;
            if (!step) {
                if (!description->text().contains("reach GitHub")) return;
                insist(!window.findChild<QTimer*>("updateStartup")->interval(),"startup was delayed");
                insist(!dialog->isVisible() && window.findChild<QPushButton*>("scan")->isEnabled(),
                       "offline check interrupted scanning");
                button->click();
                if (action=="startup-only") {
                    insist(!periodic->isActive(),"startup-only retried");
                    return done("OFFLINE");
                }
                insist(periodic->isActive() && periodic->interval()==60000,"first retry");
                insist(dialog->findChild<QLabel*>("updatePrivacy")->text().contains("retry automatically at") &&
                       named("checkUpdates")->text()=="Try again",
                       "missing automatic retry notice");
                if (action=="offline") capture(dialog,"update-offline");
                if (action=="disable") automatic->click();
                else if (action=="manual-retry") named("checkUpdates")->click();
                else periodic->start(1);
                ++step;
                return;
            }
            if (action=="disable") {
                insist(!periodic->isActive() && !automatic->isChecked(),"retry after disabling");
            } else if (action=="offline" && step<3) {
                insist(periodic->isActive() && periodic->interval()==(step==1?5:15)*60000,"retry interval");
                periodic->start(1);
                ++step;
                return;
            } else {
                insist(periodic->isActive() && periodic->interval()==6*3600000,"normal schedule did not resume");
                insist(description->text().contains(action=="offline"?"reach GitHub":"available yet"),
                       "wrong recovery message");
            }
            insist(!dialog->findChild<QLabel*>("updatePrivacy")->text().contains("retry automatically"),
                   "stale retry notice");
            return done("OFFLINE");
        }
        if (action=="missing" || action=="invalid" || action=="quarantine" || action=="schedule") {
            if (!step) {
                button->click();
                ++step;
                return;
            }
            if (step==1) {
                if (!named("checkUpdates")->isEnabled()) return;
                if (action=="schedule") {
                    if (!periodic->isActive()) return;
                    capture(dialog,"update-settings");
                } else named("checkUpdates")->click();
                ++step;
                return;
            }
            if (!named("checkUpdates")->isEnabled()) return;
            if (action=="schedule") {
                insist(automatic->isChecked()==(step!=6),"automatic preference");
                if (step==2) {
                    insist(periodic->isActive() && periodic->interval()==6*3600000,"six-hour cadence");
                    cadence->setCurrentIndex(cadence->findData(1));
                    cadence->activated(cadence->currentIndex());
                    ++step;
                } else if (step==3) {
                    insist(periodic->isActive() && periodic->interval()==3600000,"hourly cadence");
                    periodic->start(1);
                    ++step;
                } else if (step==4 && periodic->isActive() && periodic->interval()==3600000) {
                    cadence->setCurrentIndex(cadence->findData(0));
                    cadence->activated(cadence->currentIndex());
                    ++step;
                } else if (step==5) {
                    insist(!periodic->isActive(),"startup only");
                    automatic->click();
                    ++step;
                } else if (step==6) return done("SCHEDULE");
                return;
            }
            const auto info=description->text();
            insist(info.contains(action=="missing"?"available yet":action=="invalid"?"verify":"failed to start"),
                   "wrong error details");
            return done("HANDLED");
        }
        if (action=="pick-later" || action=="pick-stable" || action=="pick-back") {
            auto versions=dialog->findChild<QComboBox*>("updateVersions");
            const auto other=qEnvironmentVariable("PILOT_OTHER");
            if (!step) {
                if (!named("chooseVersion")->isEnabled()) return;
                button->click();
                insist(named("chooseVersion")->isVisible() && preview->isChecked()==(action!="pick-back"),
                    "picker missing or wrong channel");
                named("chooseVersion")->click();
                ++step;
                return;
            }
            if (step<=2) {
                if (!named("refreshVersions")->isEnabled()) return;
                const int stable=other.isEmpty()?0:1;
                insist(versions->isVisible() && versions->count()==(other.isEmpty()?1:4)
                    && versions->itemText(stable).contains(expected) && versions->itemText(stable).contains("Latest stable"),
                    "wrong version list");
                insist(!versions->itemData(stable).toJsonObject().contains("published_at"),"date in offer");
                if (action=="pick-stable") {
                    insist(versions->itemText(stable).contains("18 Dec 2026") &&
                           versions->itemData(stable,Qt::ToolTipRole).toString().contains("12:34"),"stable date");
                } else insist(versions->itemText(stable).contains("Date unavailable"),"missing date fallback");
                insist(!automatic->isVisible() && !named("installUpdate")->isVisible() &&
                       !window.findChild<QTimer*>("updateStartup")->isActive(),"update during browse");
                insist(named("prepareVersion")->text()=="Prepare downgrade","missing downgrade warning");
                if (action=="pick-back") {
                    named("dismissUpdates")->click();
                    insist(named("checkUpdates")->isVisible() && !preview->isChecked(),"back changed settings");
                    return done("UNCHANGED");
                }
                if (step==1) {
                    insist(versions->currentIndex()==stable,"latest stable should be first");
                    capture(dialog,"update-versions");
                    if (!other.isEmpty()) {
                        insist(versions->itemText(0)=="Stable releases" && versions->itemText(2)=="Pre-releases",
                               "missing release sections");
                        versions->showPopup();
                        capture(versions->view()->window(),"update-groups");
                        versions->hidePopup();
                        versions->setCurrentIndex(3);
                        insist(versions->currentText().contains(other) && versions->currentText().contains("Pre-release") &&
                               versions->currentText().contains(action=="pick-stable"?"19 Dec 2026":"Date unavailable"),
                               "earlier beta missing");
                    }
                    named("refreshVersions")->click();
                } else {
                    insist(versions->currentIndex()==(other.isEmpty()?0:3),"refresh lost selection");
                    versions->setCurrentIndex(stable);
                    named("prepareVersion")->click();
                }
                ++step;
                return;
            }
            if (step==4) {
                if (!named("refreshVersions")->isEnabled()) return;
                named("dismissUpdates")->click();
                insist(named("installUpdate")->isVisible(),"lost prepared version while browsing");
                named("dismissUpdates")->click();
                insist(!dialog->isVisible() && preview->isChecked(),"Later changed profile");
                return done("DEFERRED");
            }
            if (!named("installUpdate")->isVisible()) return;
            insist(named("installUpdate")->text()=="Restart && downgrade" && preview->isChecked() &&
                   description->text().contains("Pre-releases will be turned off"),"unsafe switch");
            capture(dialog,"update-downgrade");
            if (action=="pick-later") {
                insist(observed,"missing downgrade progress");
                named("chooseVersion")->click();
                ++step;
                return;
            }
        }
        if ((action=="defer" || action=="interrupted") && !step) {
            button->click();
            if (!automatic->isChecked()) named("checkUpdates")->click();
            ++step;
            return;
        }
        if (action=="interrupted") {
            if (!named("checkUpdates")->isEnabled()) return;
            insist(observed && progress->isHidden() && description->text().contains("interrupted") &&
                   periodic->isActive() && periodic->interval()==60000 &&
                   pulse->state()==QAbstractAnimation::Stopped && !named("installUpdate")->isVisible(),
                   "interrupted transfer left a stale offer");
            return done("INTERRUPTED");
        }
        if (step==0 && (action=="blocked" || action=="minimized")) {
            if (!button->toolTip().startsWith("Update ready")) return;
            insist(!dialog->isVisible(),"blocked notification");
            if (action=="minimized") {
                insist(pulse->state()==QAbstractAnimation::Stopped,"animating minimized");
                window.showNormal();
            } else obstacle->accept();
            ++step;
            return;
        }
        if (!dialog->isVisible()) return;
        if (!named("installUpdate")->isVisible()) return;
        if (action=="install" && expected.contains("beta")) insist(observed,"missing automatic progress");
        insist(!named("installUpdate")->isDefault() && !named("installUpdate")->autoDefault(),"unsafe default");
        insist(pulse->state()==QAbstractAnimation::Running,"no reminder pulse");
        insist(dialog->findChild<QLabel*>("updateTitle")->text().contains(expectedBuild),"wrong candidate");
        if (action=="defer" || action=="minimized" || action=="blocked") {
            if (action=="defer") insist(observed,"missing progress");
            named("dismissUpdates")->click();
            insist(!dialog->isVisible() && pulse->state()==QAbstractAnimation::Running,"no reminder after Later");
            button->setReducedMotion(true);
            insist(pulse->state()==QAbstractAnimation::Stopped && button->toolTip().startsWith("Update ready"),
                   "reduced motion");
            button->setReducedMotion(false);
            button->click();
            insist(dialog->isVisible() && named("installUpdate")->isEnabled(),"cannot reopen");
            capture(dialog,"update-ready");
            return done("LATER");
        }
        if (action=="optout") {
            preview->click();
            timer->stop();
            QTimer::singleShot(350,&window,[=]{
                insist(!named("installUpdate")->isVisible() && !preview->isChecked() &&
                       pulse->state()==QAbstractAnimation::Stopped,"stale preview");
                std::cout<<"OPTED OUT"<<std::endl;
                QCoreApplication::quit();
            });
            return;
        }
        if (observed) std::cout<<"PROGRESS"<<std::endl;
        std::cout<<"RESTART "<<lens::version<<std::endl;
        step=20;
        named("installUpdate")->click();
    });
    timer->start(30);
}
