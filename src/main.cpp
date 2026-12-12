#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

static void selectValue(QComboBox *box, const QVariant &value)
{
    box->setCurrentIndex(qMax(0, box->findData(value)));
}

static QString shortcutKey(const QFileInfo &file)
{
    if (!file.isFile())
        return {};
    const auto hash = QCryptographicHash::hash(file.canonicalFilePath().toUtf8(),
                                              QCryptographicHash::Sha256).toHex();
    return QStringLiteral("games/") + QString::fromLatin1(hash);
}

class DesktopSize final : public QWidget
{
public:
    DesktopSize()
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
        layout->addWidget(presets);
        for (const QString &preset : {QStringLiteral("1280x720"), QStringLiteral("960x540"),
                                      QStringLiteral("1600x900"), QStringLiteral("1920x1080"),
                                      QStringLiteral("2560x1440"), QStringLiteral("640x480"),
                                      QStringLiteral("800x600"), QStringLiteral("1024x768"),
                                      QStringLiteral("1440x1080")}) {
            QString label = preset;
            presets->addItem(label.replace(u'x', u'×'), preset);
        }
        presets->addItem(tr("Родное разрешение"), QStringLiteral("native"));
        presets->addItem(tr("Своё разрешение…"), QStringLiteral("custom"));
        auto *row = new QHBoxLayout(custom);
        row->setContentsMargins(0, 0, 0, 0);
        widthValue->setRange(160, 8192);
        heightValue->setRange(120, 8192);
        auto *widthLabel = new QLabel(tr("Ширина"));
        auto *heightLabel = new QLabel(tr("Высота"));
        widthLabel->setBuddy(widthValue);
        heightLabel->setBuddy(heightValue);
        row->addWidget(widthLabel);
        row->addWidget(widthValue, 1);
        row->addWidget(heightLabel);
        row->addWidget(heightValue, 1);
        for (auto *field : {widthValue, heightValue}) {
            field->setInputMethodHints(Qt::ImhDigitsOnly);
            field->setMinimumHeight(36);
        }
        layout->addWidget(custom);
        custom->hide();
        connect(presets, &QComboBox::currentIndexChanged, this, [this] {
            custom->setVisible(presets->currentData().toString() == QStringLiteral("custom"));
        });
    }

    QString value() const
    {
        const QString preset = presets->currentData().toString();
        return preset == QStringLiteral("custom")
            ? QStringLiteral("%1x%2").arg(widthValue->value()).arg(heightValue->value()) : preset;
    }

    void writeSettings(QVariantMap &settings) const
    {
        settings.insert(QStringLiteral("resolution"), value());
        settings.insert(QStringLiteral("resolutionChoice"), presets->currentData());
        settings.insert(QStringLiteral("customWidth"), widthValue->value());
        settings.insert(QStringLiteral("customHeight"), heightValue->value());
    }

    void restore(const QVariantMap &settings)
    {
        widthValue->setValue(settings.value(QStringLiteral("customWidth"), 1280).toInt());
        heightValue->setValue(settings.value(QStringLiteral("customHeight"), 720).toInt());
        const QString choice = settings.value(QStringLiteral("resolutionChoice")).toString();
        if (presets->findData(choice) >= 0) {
            selectValue(presets, choice);
            return;
        }
        const QString previous = settings.value(QStringLiteral("resolution"), QStringLiteral("1280x720"))
                                    .toString().trimmed().toLower();
        if (presets->findData(previous) >= 0) {
            selectValue(presets, previous);
            return;
        }
        const auto match = QRegularExpression(QStringLiteral("^([0-9]+)\\s*[xх×]\\s*([0-9]+)$"))
                               .match(previous);
        if (match.hasMatch()) {
            const int width = match.captured(1).toInt();
            const int height = match.captured(2).toInt();
            if (width >= widthValue->minimum() && width <= widthValue->maximum()
                && height >= heightValue->minimum() && height <= heightValue->maximum()) {
                widthValue->setValue(width);
                heightValue->setValue(height);
                selectValue(presets, QStringLiteral("custom"));
                return;
            }
        }
        selectValue(presets, QStringLiteral("1280x720"));
    }

private:
    QComboBox *presets = new QComboBox;
    QWidget *custom = new QWidget;
    QSpinBox *widthValue = new QSpinBox;
    QSpinBox *heightValue = new QSpinBox;
};

class FrameLimit final : public QWidget
{
public:
    FrameLimit()
    {
        setToolTip(tr("Лимит кадров DXVK. Частота экрана настраивается в KDE."));
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        presets->addItem(tr("Из игры"), 0);
        presets->addItem(tr("Без лимита DXVK"), -1);
        for (const int value : {30, 40, 45, 50, 60, 72, 90, 120, 144})
            presets->addItem(tr("%1 FPS").arg(value), value);
        presets->addItem(tr("Свой лимит…"), QStringLiteral("custom"));
        custom->setRange(1, 360);
        custom->setValue(60);
        custom->setSuffix(tr(" FPS"));
        custom->setInputMethodHints(Qt::ImhDigitsOnly);
        layout->addWidget(presets, 1);
        layout->addWidget(custom);
        custom->hide();
        connect(presets, &QComboBox::currentIndexChanged, this, [this] {
            custom->setVisible(presets->currentData().toString() == QStringLiteral("custom"));
        });
    }

    int value() const
    {
        if (presets->currentData().toString() == QStringLiteral("custom"))
            return custom->value();
        return presets->currentData().toInt();
    }

    void writeSettings(QVariantMap &settings) const
    {
        settings.insert(QStringLiteral("fps"), value());
        settings.insert(QStringLiteral("fpsChoice"), presets->currentData());
        settings.insert(QStringLiteral("customFps"), custom->value());
    }

    void restore(const QVariantMap &settings)
    {
        custom->setValue(settings.value(QStringLiteral("customFps"), 60).toInt());
        const auto current = settings.value(QStringLiteral("fpsChoice"));
        if (current.isValid() && presets->findData(current) >= 0) {
            selectValue(presets, current);
            return;
        }
        const int value = settings.value(QStringLiteral("fps")).toInt();
        if (presets->findData(value) >= 0) {
            selectValue(presets, value);
        } else if (value > 0 && value <= 360) {
            custom->setValue(value);
            selectValue(presets, QStringLiteral("custom"));
        } else {
            selectValue(presets, 0);
        }
    }

private:
    QComboBox *presets = new QComboBox;
    QSpinBox *custom = new QSpinBox;
};

class Launcher final : public QWidget
{
public:
    Launcher()
    {
        setWindowTitle(tr("Vermeer Run"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("applications-games")));
        setMinimumSize(345, 430);
        resize(540, 655);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 14, 16, 14);
        layout->setSpacing(11);

        auto *title = new QLabel(tr("Vermeer Run"));
        QFont heading = title->font();
        heading.setPointSize(heading.pointSize() + 8);
        heading.setBold(true);
        title->setFont(heading);
        layout->addWidget(title);

        tabs = new QTabWidget;
        libraryTab = libraryPage();
        tabs->addTab(libraryTab, tr("Библиотека"));
        launchTab = launchPage();
        tabs->addTab(launchTab, tr("Запуск"));
        tabs->addTab(tuningPage(), tr("Настройки"));
        tabs->addTab(protonPage(), tr("Proton"));
        output = new QPlainTextEdit;
        output->setReadOnly(true);
        output->setMaximumBlockCount(1000);
        output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        output->setPlaceholderText(tr("Здесь появится вывод запуска."));
        tabs->addTab(output, tr("Журнал"));
        layout->addWidget(tabs, 1);

        status = new QLabel;
        status->setWordWrap(true);
        auto *footer = new QHBoxLayout;
        footer->addWidget(status, 1);
        stop = new QPushButton(tr("Остановить"));
        stop->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-stop")));
        stop->setMinimumHeight(36);
        footer->addWidget(stop);
        layout->addLayout(footer);
        connect(stop, &QPushButton::clicked, this, [this] {
            status->setText(tr("Останавливаю сеанс…"));
            process.terminate();
        });

        process.setProcessChannelMode(QProcess::MergedChannels);
        connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
            output->moveCursor(QTextCursor::End);
            const QString chunk = QString::fromUtf8(process.readAllStandardOutput());
            output->insertPlainText(chunk);
            if (!downloading && chunk.contains(QStringLiteral("Сеанс vermeer-run-")))
                status->setText(tr("Сеанс Proton / FEX запущен."));

        });
        connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            refreshState();
            if (downloading)
                refreshRunners();
            if (exit == QProcess::NormalExit && code == 0) {
                status->setText(tr("Завершено"));
            } else if (output->toPlainText().contains(QStringLiteral("префикс steam уже используется"))) {
                status->setText(tr("Закрой текущий Steam и запусти ярлык снова."));
            } else {
                status->setText(tr("Завершено с кодом %1. Подробности в журнале.").arg(code));
            }
            downloading = false;
        });
        connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                status->setText(tr("Ошибка запуска: %1").arg(process.errorString()));
                refreshState();
            }
        });

        refreshRunners();
        reloadSettings();
        updateProfileState();
        refreshLibrary();
        tabs->setCurrentWidget(libraryTab);
        refreshState();
    }

    void playSteamShortcut(uint appId)
    {
        const QString key = QStringLiteral("games/steam-") + QString::number(appId);
        settings.sync();
        refreshLibrary(key);
        const auto *item = library->currentItem();
        if (item && item->data(Qt::UserRole).toString() == key)
            openShortcut(true, false);
        else
            status->setText(tr("Ярлык Steam не найден в библиотеке."));
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (process.state() != QProcess::NotRunning) {
            if (downloading ||
                QMessageBox::question(this, tr("Остановка сеанса"),
                                  tr("Остановить запущенный сеанс и закрыть Vermeer Run?"))
                    != QMessageBox::Yes) {
                event->ignore();
                return;
            }
            process.terminate();
            if (!process.waitForFinished(8000)) {
                status->setText(tr("Сеанс ещё останавливается."));
                event->ignore();
                return;
            }
        }
        saveSettings();
        QWidget::closeEvent(event);
    }

private:
    static QString command()
    {
        const QString installed = QDir::home().filePath(QStringLiteral(".local/bin/vermeer-run"));
        if (QFileInfo(installed).isExecutable())
            return installed;
        const QString system = QStandardPaths::findExecutable(QStringLiteral("vermeer-run"));
        return system.isEmpty() ? QStringLiteral("/usr/local/bin/vermeer-run") : system;
    }

    QWidget *libraryPage()
    {
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(10, 12, 10, 12);
        layout->setSpacing(10);

        auto *toolbar = new QHBoxLayout;
        librarySteam = new QPushButton(tr("Steam"));
        librarySteam->setIcon(QIcon::fromTheme(QStringLiteral("steam"),
                                               QIcon::fromTheme(QStringLiteral("applications-games"))));
        addShortcut = new QPushButton(tr("Добавить игру или программу"));
        addShortcut->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
        toolbar->addWidget(librarySteam);
        toolbar->addWidget(addShortcut, 1);
        auto *installGame = new QPushButton(tr("Установщик…"));
        installGame->setToolTip(tr("Запустить Windows-установщик в отдельном префиксе"));
        toolbar->addWidget(installGame);
        connect(installGame, &QPushButton::clicked, this, [this] { runInstaller(); });
        layout->addLayout(toolbar);
        connect(librarySteam, &QPushButton::clicked, this, [this] { launchStandaloneSteam(false); });
        connect(addShortcut, &QPushButton::clicked, this, [this] {
            const QString chosen = QFileDialog::getOpenFileName(this, tr("Добавить приложение"),
                                                               QDir::homePath());
            if (chosen.isEmpty())
                return;
            selectFile(chosen);
            saveGameProfile();
            tabs->setCurrentWidget(launchTab);
        });

        search = new QLineEdit;
        search->setPlaceholderText(tr("Поиск по библиотеке"));
        search->setClearButtonEnabled(true);
        layout->addWidget(search);
        library = new QListWidget;
        library->setAlternatingRowColors(true);
        library->setWordWrap(true);
        library->setTextElideMode(Qt::ElideRight);
        library->setAccessibleName(tr("Игры и программы"));
        layout->addWidget(library, 1);
        emptyLibrary = new QLabel(tr("Добавь EXE, Linux-программу или AppImage."));
        emptyLibrary->setAlignment(Qt::AlignCenter);
        emptyLibrary->setWordWrap(true);
        layout->addWidget(emptyLibrary, 1);
        auto *actions = new QHBoxLayout;
        playShortcut = new QPushButton(tr("Запустить…"));
        playShortcut->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
        editShortcut = new QPushButton(tr("Настроить"));
        renameShortcut = new QPushButton(tr("Имя…"));
        removeShortcut = new QPushButton(tr("Убрать"));
        removeShortcut->setToolTip(tr("Убрать ярлык из библиотеки"));
        for (auto *button : {playShortcut, editShortcut, renameShortcut, removeShortcut}) {
            button->setMinimumHeight(36);
            actions->addWidget(button, button == playShortcut ? 1 : 0);
        }
        layout->addLayout(actions);

        connect(search, &QLineEdit::textChanged, this, [this] { refreshLibrary(); });
        connect(library, &QListWidget::currentItemChanged, this, [this] { updateLibraryState(); });
        connect(library, &QListWidget::itemActivated, this, [this] { openShortcut(true, false); });
        library->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(library, &QListWidget::customContextMenuRequested, this, [this](const QPoint &point) {
            auto *item = library->itemAt(point);
            if (!item)
                return;
            library->setCurrentItem(item);
            const auto entry = settings.value(item->data(Qt::UserRole).toString()).toMap();
            QMenu menu(this);
            auto *launchSaved = menu.addAction(tr("Запустить с сохранёнными параметрами"));
            launchSaved->setEnabled(process.state() == QProcess::NotRunning);
            auto *folder = menu.addAction(tr("Открыть папку приложения"));
            const QFileInfo file(entry.value(QStringLiteral("file")).toString());
            folder->setEnabled(file.isFile());
            auto *prefixEntry = menu.addAction(tr("Открыть Wine-префикс"));
            prefixEntry->setEnabled(entry.value(QStringLiteral("mode")).toInt() == 1);
            const auto *selected = menu.exec(library->viewport()->mapToGlobal(point));
            if (selected == launchSaved)
                openShortcut(true, false);
            else if (selected == folder)
                openFolder(file.absolutePath());
            else if (selected == prefixEntry)
                openShortcutPrefix(entry);
        });
        connect(playShortcut, &QPushButton::clicked, this, [this] { openShortcut(true); });
        connect(editShortcut, &QPushButton::clicked, this, [this] { openShortcut(false); });
        connect(renameShortcut, &QPushButton::clicked, this, [this] {
            const auto *item = library->currentItem();
            if (!item)
                return;
            const QString key = item->data(Qt::UserRole).toString();
            auto entry = settings.value(key).toMap();
            bool accepted = false;
            const QString name = QInputDialog::getText(this, tr("Имя ярлыка"), tr("Название"),
                QLineEdit::Normal, entry.value(QStringLiteral("name")).toString(), &accepted).trimmed();
            if (accepted && !name.isEmpty()) {
                entry.insert(QStringLiteral("name"), name);
                settings.setValue(key, entry);
                settings.sync();
                refreshLibrary(key);
            }
        });
        connect(removeShortcut, &QPushButton::clicked, this, [this] {
            if (const auto *item = library->currentItem()) {
                settings.remove(item->data(Qt::UserRole).toString());
                settings.sync();
                refreshLibrary();
                updateProfileState();
            }
        });
        return page;
    }

    void refreshLibrary(const QString &wanted = {})
    {
        const QString selected = !wanted.isEmpty() ? wanted
            : library->currentItem() ? library->currentItem()->data(Qt::UserRole).toString() : QString();
        library->clear();
        settings.beginGroup(QStringLiteral("games"));
        const auto keys = settings.childKeys();
        for (const QString &key : keys) {
            const QVariantMap entry = settings.value(key).toMap();
            const QString file = entry.value(QStringLiteral("file")).toString();
            const QString appId = entry.value(QStringLiteral("steamAppId")).toString();
            const bool steamGame = key.startsWith(QStringLiteral("steam-"));
            const QString name = entry.value(QStringLiteral("name")).toString();
            if ((!steamGame && file.isEmpty()) || !name.contains(search->text(), Qt::CaseInsensitive))
                continue;
            const bool windows = entry.value(QStringLiteral("mode")).toInt() == 1;
            auto *item = new QListWidgetItem(QIcon::fromTheme(windows
                ? QStringLiteral("applications-games") : QStringLiteral("application-x-executable")),
                name + (steamGame ? tr("  ·  Steam") : windows ? tr("  ·  Windows") : tr("  ·  Linux")),
                library);
            item->setSizeHint(QSize(0, 52));
            item->setToolTip(steamGame ? tr("Steam App ID %1").arg(appId) : file);
            item->setData(Qt::UserRole, QStringLiteral("games/") + key);
            if (item->data(Qt::UserRole) == selected)
                library->setCurrentItem(item);
        }
        settings.endGroup();
        library->sortItems();
        if (!library->currentItem() && library->count())
            library->setCurrentRow(0);
        library->setVisible(library->count() > 0);
        emptyLibrary->setVisible(library->count() == 0);
        emptyLibrary->setText(search->text().isEmpty()
            ? tr("Добавь EXE, Linux-программу или AppImage.") : tr("Ничего не найдено."));
        updateLibraryState();
    }

    void updateLibraryState()
    {
        const bool selected = library->currentItem();
        const bool idle = process.state() == QProcess::NotRunning;
        librarySteam->setEnabled(idle);
        playShortcut->setEnabled(selected && idle);
        editShortcut->setEnabled(selected);
        renameShortcut->setEnabled(selected);
        removeShortcut->setEnabled(selected);
    }

    static QString prefixName(const QFileInfo &file)
    {
        QString name = file.completeBaseName();
        name.replace(QRegularExpression(QStringLiteral("[^\\w.-]+"),
                                        QRegularExpression::UseUnicodePropertiesOption), QStringLiteral("-"));
        name.remove(QRegularExpression(QStringLiteral("^[.-]+|[.-]+$")));
        return name.isEmpty() ? QStringLiteral("program") : name;
    }

    void openFolder(const QString &path)
    {
        if (!QFileInfo(path).isDir() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            status->setText(tr("Папка пока недоступна."));
    }

    void openShortcutPrefix(const QVariantMap &entry)
    {
        const QString name = entry.value(QStringLiteral("prefix")).toString().trimmed();
        const bool usesSteam = entry.value(QStringLiteral("steam")).toBool();
        const auto file = QFileInfo(entry.value(QStringLiteral("file")).toString());
        openPrefix(name.isEmpty() ? (usesSteam ? QStringLiteral("steam") : prefixName(file)) : name);
    }

    void openPrefix(const QString &name)
    {
        if (name.isEmpty() || name.contains(u'/') || name == QStringLiteral("..")
            || name == QStringLiteral(".")) {
            status->setText(tr("Укажи имя префикса."));
            return;
        }
        const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        openFolder(QDir(data).filePath(QStringLiteral("vermeer-run/prefixes/") + name));
    }

    void runInstaller()
    {
        if (process.state() != QProcess::NotRunning)
            return;
        const QString file = QFileDialog::getOpenFileName(this, tr("Windows-установщик"),
            QDir::homePath(), tr("Windows EXE (*.exe *.EXE)"));
        if (file.isEmpty())
            return;
        bool accepted = false;
        const QString name = QInputDialog::getText(this, tr("Префикс установщика"),
            tr("Имя нового или существующего префикса"), QLineEdit::Normal,
            prefixName(QFileInfo(file)), &accepted).trimmed();
        if (!accepted || name.isEmpty())
            return;
        path->setText(file);
        restoreConfiguration({{QStringLiteral("mode"), 1}, {QStringLiteral("prefix"), name},
                              {QStringLiteral("desktop"), true}, {QStringLiteral("resolution"),
                               QStringLiteral("1024x768")}});
        tabs->setCurrentWidget(launchTab);
        launchWithOptions(QFileInfo(file).fileName(), false);
    }

    static QComboBox *copyChoices(const QComboBox *source)
    {
        auto *box = new QComboBox;
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(12);
        for (int i = 0; i < source->count(); ++i)
            box->addItem(source->itemText(i), source->itemData(i));
        box->setCurrentIndex(source->currentIndex());
        return box;
    }

    void launchWithOptions(const QString &title, bool steamGame, const QString &key = {})
    {
        QDialog dialog(this);
        dialog.setWindowTitle(title.isEmpty() ? tr("Параметры запуска") : title);
        auto *box = new QVBoxLayout(&dialog);
        auto *form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        auto *protonChoice = copyChoices(runner);
        auto *versionChoice = copyChoices(version);
        auto *rendererChoice = copyChoices(renderer);
        auto *syncChoice = copyChoices(syncMode);
        form->addRow(tr("Proton"), protonChoice);
        versionChoice->setParent(&dialog);
        if (steamGame)
            versionChoice->hide();
        else
            form->addRow(tr("Версия Windows для EXE"), versionChoice);
        form->addRow(tr("Direct3D"), rendererChoice);
        form->addRow(tr("Синхронизация"), syncChoice);
        auto *desktopChoice = new QCheckBox(tr("Рабочий стол Wine"));
        desktopChoice->setChecked(desktop->isChecked());
        form->addRow(desktopChoice);
        auto *fullscreenChoice = new QCheckBox(tr("Полный экран с сохранением пропорций"));
        fullscreenChoice->setChecked(fullscreen->isChecked());
        form->addRow(fullscreenChoice);
        auto *resolutionChoice = new DesktopSize;
        auto values = configuration();
        resolutionChoice->restore(values);
        resolutionChoice->setVisible(desktopChoice->isChecked());
        auto *fpsChoice = new FrameLimit;
        fpsChoice->restore(values);
        form->addRow(resolutionChoice);
        form->addRow(tr("Лимит кадров"), fpsChoice);
        auto *hudChoice = new QCheckBox(tr("Показать MangoHud"));
        hudChoice->setChecked(hud->isChecked());
        form->addRow(hudChoice);
        auto *saveChoice = new QCheckBox(tr("Сохранить для этого ярлыка"), &dialog);
        if (key.isEmpty())
            saveChoice->hide();
        else
            form->addRow(saveChoice);
        box->addLayout(form);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto *accept = buttons->addButton(tr("Запустить"), QDialogButtonBox::AcceptRole);
        accept->setDefault(true);
        box->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(desktopChoice, &QCheckBox::toggled, resolutionChoice, &QWidget::setVisible);
        connect(desktopChoice, &QCheckBox::toggled, &dialog, [fullscreenChoice](bool enabled) {
            if (!enabled)
                fullscreenChoice->setChecked(false);
        });
        connect(fullscreenChoice, &QCheckBox::toggled, &dialog, [desktopChoice](bool enabled) {
            if (enabled)
                desktopChoice->setChecked(true);
        });
        if (dialog.exec() != QDialog::Accepted)
            return;

        const auto old = values;
        values.insert(QStringLiteral("runner"), protonChoice->currentData());
        values.insert(QStringLiteral("version"), versionChoice->currentData());
        values.insert(QStringLiteral("renderer"), rendererChoice->currentData());
        values.insert(QStringLiteral("sync"), syncChoice->currentData());
        values.insert(QStringLiteral("desktop"), desktopChoice->isChecked());
        values.insert(QStringLiteral("fullscreen"), fullscreenChoice->isChecked());
        values.insert(QStringLiteral("hud"), hudChoice->isChecked());
        if (desktopChoice->isChecked() && values.value(QStringLiteral("display")) == QStringLiteral("wayland"))
            values.insert(QStringLiteral("display"), QStringLiteral("x11"));
        resolutionChoice->writeSettings(values);
        fpsChoice->writeSettings(values);
        if (saveChoice->isChecked()) {
            const auto entry = settings.value(key).toMap();
            values.insert(QStringLiteral("name"), entry.value(QStringLiteral("name")));
            if (!steamGame)
                values.insert(QStringLiteral("file"), entry.value(QStringLiteral("file")));
            settings.setValue(key, values);
            settings.sync();
        }
        restoreConfiguration(values);
        launch(steamGame, {}, steamGame, key.isEmpty() || saveChoice->isChecked());
        if (!key.isEmpty() && !saveChoice->isChecked())
            restoreConfiguration(old);
    }

    void openShortcut(bool startNow, bool configure = true)
    {
        const auto *item = library->currentItem();
        if (!item || (startNow && process.state() != QProcess::NotRunning))
            return;
        const QString key = item->data(Qt::UserRole).toString();
        const auto entry = settings.value(key).toMap();
        restoreConfiguration(entry);
        const QString title = entry.value(QStringLiteral("name")).toString();
        if (key.startsWith(QStringLiteral("games/steam-"))) {
            if (startNow && configure)
                launchWithOptions(title, true, key);
            else if (startNow)
                launch(true, {}, true);
            else {
                tabs->setCurrentIndex(2);
                tuningTabs->setCurrentIndex(1);
            }
            return;
        }
        const QString file = entry.value(QStringLiteral("file")).toString();
        path->setText(file);
        if (!startNow || !QFileInfo(file).isFile()) {
            tabs->setCurrentWidget(launchTab);
            if (!QFileInfo(file).isFile())
                status->setText(tr("Файл перемещён. Выбери его новое расположение."));
            return;
        }
        if (configure && mode->currentData().toBool())
            launchWithOptions(title, false, key);
        else
            launch();
    }

    void selectFile(const QString &file)
    {
        path->setText(file);
        const auto saved = settings.value(gameKey()).toMap();
        if (!saved.isEmpty()) {
            restoreConfiguration(saved);
            return;
        }
        const bool windows = file.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive);
        restoreConfiguration({{QStringLiteral("mode"), windows ? 1 : 0}});
    }

    QWidget *launchPage()
    {
        auto *page = new QWidget;
        auto *fields = new QVBoxLayout(page);
        fields->setContentsMargins(10, 12, 10, 12);
        fields->setSpacing(11);

        auto *modeRow = new QHBoxLayout;
        mode = new QComboBox;
        mode->addItem(tr("Linux · x86 / ARM64"), false);
        mode->addItem(tr("Windows · Proton"), true);
        modeRow->addWidget(mode, 1);
        fields->addLayout(modeRow);

        auto *fileRow = new QHBoxLayout;
        path = new QLineEdit;
        path->setPlaceholderText(tr("Путь к приложению"));
        auto *browse = new QPushButton(tr("Выбрать…"));
        browse->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
        fileRow->addWidget(path, 1);
        fileRow->addWidget(browse);
        fields->addLayout(fileRow);

        auto *form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(13);
        form->setVerticalSpacing(8);

        runner = new QComboBox;
        runner->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        runner->setMinimumContentsLength(10);
        form->addRow(tr("Версия Proton"), runner);
        profile = new QComboBox;
        profile->addItem(tr("Баланс"), QStringLiteral("balanced"));
        profile->addItem(tr("Игровой"), QStringLiteral("gaming"));
        profile->addItem(tr("Совместимость"), QStringLiteral("compatibility"));
        form->addRow(tr("Профиль FEX"), profile);

        prefix = new QLineEdit;
        prefix->setPlaceholderText(tr("Автоматически"));
        form->addRow(tr("Префикс"), prefix);
        options = new QLineEdit;
        options->setPlaceholderText(tr("Например, -fullscreen"));
        form->addRow(tr("Аргументы"), options);
        fields->addLayout(form);

        steam = new QCheckBox(tr("Запустить Windows Steam"));
        desktop = new QCheckBox(tr("Рабочий стол Wine"));
        fullscreen = new QCheckBox(tr("Полный экран с сохранением пропорций"));
        fullscreen->setToolTip(tr("Панели KDE скрываются. При повороте подстраивается окно, размер внутри игры сохраняется."));
        hud = new QCheckBox(tr("MangoHud"));
        auto *steamRow = new QHBoxLayout;
        steamRow->addWidget(steam, 1);
        steamOnly = new QPushButton(tr("Только Steam"));
        steamRow->addWidget(steamOnly);
        fields->addLayout(steamRow);
        fields->addWidget(desktop);
        fields->addWidget(fullscreen);
        size = new DesktopSize;
        fields->addWidget(size);
        fps = new FrameLimit;
        auto *fpsRow = new QFormLayout;
        fpsRow->addRow(tr("Лимит кадров"), fps);
        fields->addLayout(fpsRow);
        fields->addWidget(hud);

        auto *profiles = new QHBoxLayout;
        saveGame = new QPushButton(tr("Сохранить в библиотеку"));
        loadGame = new QPushButton(tr("Загрузить"));
        profiles->addWidget(saveGame, 1);
        profiles->addWidget(loadGame);
        fields->addLayout(profiles);
        fields->addStretch(1);

        auto *buttons = new QHBoxLayout;
        start = new QPushButton(tr("Запустить"));
        start->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
        start->setMinimumHeight(40);
        buttons->addWidget(start);
        fields->addLayout(buttons);

        connect(browse, &QPushButton::clicked, this, [this] {
            const QString selected = QFileDialog::getOpenFileName(this, tr("Выбрать приложение"),
                path->text().isEmpty() ? QDir::homePath() : QFileInfo(path->text()).absolutePath());
            if (selected.isEmpty())
                return;
            selectFile(selected);
        });
        connect(start, &QPushButton::clicked, this, [this] { launch(); });
        connect(steamOnly, &QPushButton::clicked, this, [this] { launchStandaloneSteam(true); });
        connect(mode, &QComboBox::currentIndexChanged, this, [this] { refreshState(); });
        connect(desktop, &QCheckBox::toggled, this, [this](bool enabled) {
            if (!enabled)
                fullscreen->setChecked(false);
            refreshState();
        });
        connect(fullscreen, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled)
                desktop->setChecked(true);
        });
        connect(steam, &QCheckBox::toggled, this, [this] { refreshState(); });
        connect(path, &QLineEdit::textChanged, this, [this] {
            refreshState();
            updateProfileState();
        });
        connect(path, &QLineEdit::editingFinished, this, [this] { updateProfileState(); });
        connect(loadGame, &QPushButton::clicked, this, [this] { loadGameProfile(); });
        connect(saveGame, &QPushButton::clicked, this, [this] { saveGameProfile(); });

        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(page);
        return scroll;
    }

    static QComboBox *choices(std::initializer_list<std::pair<QString, QString>> entries)
    {
        auto *box = new QComboBox;
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(12);
        for (const auto &[label, value] : entries)
            box->addItem(label, value);
        return box;
    }

    QFormLayout *tuningSection(QTabWidget *pages, const QString &name)
    {
        auto *section = new QWidget;
        auto *form = new QFormLayout(section);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        form->setContentsMargins(10, 12, 10, 12);
        form->setVerticalSpacing(9);
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(section);
        pages->addTab(scroll, name);
        return form;
    }

    QWidget *tuningPage()
    {
        auto *pages = new QTabWidget;
        tuningTabs = pages;
        auto *graphics = tuningSection(pages, tr("Графика"));
        auto *device = choices({{tr("Баланс · 720p / 60"), QStringLiteral("balanced")},
                                {tr("Экономия · 540p / 30"), QStringLiteral("eco")},
                                {tr("Плавность · 720p / 90"), QStringLiteral("fast")}});
        auto *apply = new QPushButton(tr("Применить"));
        auto *preset = new QHBoxLayout;
        preset->addWidget(device, 1);
        preset->addWidget(apply);
        graphics->addRow(tr("Adreno 740"), preset);
        renderer = choices({{tr("Авто"), QStringLiteral("auto")},
                            {tr("Vulkan · DXVK / VKD3D"), QStringLiteral("vulkan")},
                            {tr("OpenGL · WineD3D"), QStringLiteral("opengl")}});
        graphics->addRow(tr("Direct3D"), renderer);
        windowDriver = choices({{tr("Авто"), QStringLiteral("auto")},
                                {QStringLiteral("XWayland"), QStringLiteral("x11")},
                                {QStringLiteral("Wayland"), QStringLiteral("wayland")}});
        graphics->addRow(tr("Драйвер окон"), windowDriver);
        vsync = choices({{tr("Из игры"), QStringLiteral("auto")},
                         {tr("Включить"), QStringLiteral("on")},
                         {tr("Выключить"), QStringLiteral("off")}});
        graphics->addRow(tr("VSync DXVK"), vsync);
        shaderCache = choices({{tr("Авто"), QStringLiteral("auto")},
                               {tr("Включить"), QStringLiteral("on")},
                               {tr("Выключить"), QStringLiteral("off")}});
        graphics->addRow(tr("Кэш шейдеров"), shaderCache);
        noD3d12 = new QCheckBox(tr("Отключить Direct3D 12"));
        graphics->addRow(noD3d12);
        connect(apply, &QPushButton::clicked, this, [this, device] {
            const QString preset = device->currentData().toString();
            const bool eco = preset == QStringLiteral("eco");
            const bool fast = preset == QStringLiteral("fast");
            mode->setCurrentIndex(1);
            desktop->setChecked(true);
            auto values = configuration();
            values.remove(QStringLiteral("resolutionChoice"));
            values.remove(QStringLiteral("fpsChoice"));
            values.insert(QStringLiteral("resolution"), eco ? QStringLiteral("960x540") : QStringLiteral("1280x720"));
            values.insert(QStringLiteral("fps"), eco ? 30 : fast ? 90 : 60);
            size->restore(values);
            fps->restore(values);
            selectValue(renderer, QStringLiteral("vulkan"));
            selectValue(windowDriver, QStringLiteral("x11"));
            selectValue(vsync, QStringLiteral("auto"));
            selectValue(shaderCache, QStringLiteral("on"));
            selectValue(profile, fast ? QStringLiteral("gaming") : QStringLiteral("balanced"));
            selectValue(syncMode, QStringLiteral("auto"));
            status->setText(tr("Профиль применён к следующему запуску."));
        });

        auto *windows = tuningSection(pages, tr("Windows"));
        version = choices({{tr("Как в префиксе"), QString()},
                           {QStringLiteral("Windows 11"), QStringLiteral("win11")},
                           {QStringLiteral("Windows 10"), QStringLiteral("win10")},
                           {QStringLiteral("Windows 8.1"), QStringLiteral("win81")},
                           {QStringLiteral("Windows 8"), QStringLiteral("win8")},
                           {QStringLiteral("Windows 7"), QStringLiteral("win7")},
                           {QStringLiteral("Windows Vista"), QStringLiteral("vista")},
                           {QStringLiteral("Windows XP"), QStringLiteral("winxp")},
                           {QStringLiteral("Windows XP x64"), QStringLiteral("winxp64")},
                           {QStringLiteral("Windows 2000"), QStringLiteral("win2k")},
                           {QStringLiteral("Windows 98"), QStringLiteral("win98")},
                           {tr("Сбросить для EXE"), QStringLiteral("default")}});
        windows->addRow(tr("Версия для EXE"), version);
        syncMode = choices({{tr("Авто"), QStringLiteral("auto")},
                            {QStringLiteral("NTSync"), QStringLiteral("ntsync")},
                            {QStringLiteral("FSync"), QStringLiteral("fsync")},
                            {QStringLiteral("ESync"), QStringLiteral("esync")},
                            {QStringLiteral("Wine Server"), QStringLiteral("server")}});
        syncMode->setToolTip(tr("Доступность зависит от ядра и сборки Proton. См. «Проверить систему»."));
        windows->addRow(tr("Синхронизация"), syncMode);
        steamAppId = new QLineEdit;
        steamAppId->setPlaceholderText(tr("Steam App ID"));
        windows->addRow(tr("Игра из Steam"), steamAppId);
        auto *steamActions = new QHBoxLayout;
        steamLibrary = new QPushButton(tr("Запустить"));
        saveSteamGame = new QPushButton(tr("В библиотеку"));
        steamActions->addWidget(steamLibrary);
        steamActions->addWidget(saveSteamGame);
        windows->addRow(steamActions);
        steamOptions = new QLineEdit;
        steamOptions->setPlaceholderText(tr("Например, -silent"));
        windows->addRow(tr("Аргументы Steam"), steamOptions);
        connect(steamAppId, &QLineEdit::textChanged, this, [this] { refreshState(); });
        connect(steamLibrary, &QPushButton::clicked, this, [this] {
            launch(true, {}, true);
        });
        connect(saveSteamGame, &QPushButton::clicked, this, [this] {
            const QString id = QString::number(steamAppId->text().toUInt());
            const QString key = QStringLiteral("games/steam-") + id;
            auto entry = configuration();
            const auto previous = settings.value(key).toMap();
            if (previous.isEmpty()) {
                bool accepted = false;
                const QString label = QInputDialog::getText(this, tr("Добавить игру Steam"),
                    tr("Название"), QLineEdit::Normal, tr("Steam %1").arg(id), &accepted).trimmed();
                if (!accepted || label.isEmpty())
                    return;
                entry.insert(QStringLiteral("name"), label);
            } else {
                entry.insert(QStringLiteral("name"), previous.value(QStringLiteral("name")));
            }
            entry.insert(QStringLiteral("mode"), 1);
            entry.insert(QStringLiteral("steam"), true);
            entry.insert(QStringLiteral("steamAppId"), id);
            settings.setValue(key, entry);
            settings.sync();
            refreshLibrary(key);
            status->setText(tr("Игра Steam сохранена в библиотеке."));
        });
        wineTools = new QWidget;
        auto *toolRow = new QHBoxLayout(wineTools);
        toolRow->setContentsMargins(0, 0, 0, 0);
        for (const QString &tool : {QStringLiteral("winecfg"), QStringLiteral("regedit"),
                                   QStringLiteral("control")}) {
            auto *button = new QPushButton(tool);
            toolRow->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, tool] { launch(false, tool); });
        }
        windows->addRow(tr("Утилиты префикса"), wineTools);
        auto *prefixFolder = new QPushButton(tr("Открыть папку префикса"));
        windows->addRow(prefixFolder);
        connect(prefixFolder, &QPushButton::clicked, this, [this] { openPrefix(currentPrefix()); });

        auto *session = tuningSection(pages, tr("Окружение"));
        workdir = new QLineEdit;
        workdir->setPlaceholderText(tr("Папка программы"));
        auto *folder = new QPushButton(tr("Выбрать…"));
        auto *directory = new QHBoxLayout;
        directory->addWidget(workdir, 1);
        directory->addWidget(folder);
        session->addRow(tr("Рабочая папка"), directory);
        connect(folder, &QPushButton::clicked, this, [this] {
            const QString value = QFileDialog::getExistingDirectory(this, tr("Рабочая папка"),
                workdir->text().isEmpty() ? QDir::homePath() : workdir->text());
            if (!value.isEmpty())
                workdir->setText(value);
        });
        environment = new QPlainTextEdit;
        environment->setPlaceholderText(tr("Одна переменная KEY=VALUE на строку\nНапример, DXVK_HUD=compiler"));
        environment->setFixedHeight(112);
        session->addRow(environment);
        protonLog = new QCheckBox(tr("Сохранять подробный журнал Proton"));
        session->addRow(protonLog);
        diagnostics = new QPushButton(tr("Проверить систему"));
        session->addRow(diagnostics);
        connect(diagnostics, &QPushButton::clicked, this, [this] {
            tabs->setCurrentWidget(output);
            run({QStringLiteral("--diagnose")}, false);
        });
        return pages;
    }

    QWidget *protonPage()
    {
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(12, 14, 12, 14);
        layout->setSpacing(11);
        auto *form = new QFormLayout;
        provider = new QComboBox;
        provider->addItem(QStringLiteral("GE-Proton"), QStringLiteral("ge"));
        provider->addItem(QStringLiteral("Proton-CachyOS"), QStringLiteral("cachy"));
        tag = new QLineEdit;
        tag->setPlaceholderText(tr("Последний релиз"));
        form->addRow(tr("Сборка ARM64"), provider);
        form->addRow(tr("Тег версии"), tag);
        layout->addLayout(form);
        install = new QPushButton(tr("Скачать Proton"));
        install->setIcon(QIcon::fromTheme(QStringLiteral("download")));
        install->setMinimumHeight(40);
        layout->addWidget(install);
        installed = new QLabel;
        installed->setWordWrap(true);
        installed->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(installed);
        layout->addStretch(1);
        connect(install, &QPushButton::clicked, this, [this] {
            QStringList args{QStringLiteral("--install-proton"), provider->currentData().toString()};
            if (!tag->text().trimmed().isEmpty())
                args << QStringLiteral("--proton-tag") << tag->text().trimmed();
            run(args, true);
        });
        return page;
    }

    void refreshRunners()
    {
        const QString selected = runner->currentData().toString().isEmpty()
            ? settings.value(QStringLiteral("runner")).toString() : runner->currentData().toString();
        runner->clear();
        runner->addItem(tr("Авто"), QString());
        QProcess list;
        list.start(command(), {QStringLiteral("--list-protons")});
        QStringList names;
        if (list.waitForFinished(2200) && list.exitCode() == 0) {
            for (const QString &line : QString::fromUtf8(list.readAllStandardOutput()).split(u'\n')) {
                auto index = line.indexOf(u'\t');
                if (index > 0) {
                    const QString name = line.left(index);
                    names << name;
                    runner->addItem(name, name);
                }
            }
        }
        runner->setCurrentIndex(qMax(0, runner->findData(selected)));
        installed->setText(names.isEmpty() ? tr("Версии Proton пока отсутствуют.")
                                          : names.join(u'\n'));
    }

    void refreshState()
    {
        if (!status)
            return;
        const bool windows = mode->currentData().toBool();
        const bool busy = process.state() != QProcess::NotRunning;
        runner->setEnabled(windows);
        prefix->setEnabled(windows);
        desktop->setEnabled(windows);
        fullscreen->setEnabled(windows);
        steam->setEnabled(windows);
        const bool virtualDesktop = windows && desktop->isChecked();
        size->setVisible(virtualDesktop);
        fps->setEnabled(windows);
        start->setEnabled(!busy && (!path->text().trimmed().isEmpty() ||
                                   (windows && steam->isChecked())));
        stop->setEnabled(busy && !downloading);
        install->setEnabled(!busy);
        steamOnly->setEnabled(!busy);
        const bool appIdSet = steamAppId->text().toUInt() > 0;
        steamLibrary->setEnabled(!busy && appIdSet);
        saveSteamGame->setEnabled(appIdSet);
        wineTools->setEnabled(!busy);
        diagnostics->setEnabled(!busy);
        updateLibraryState();
    }

    QVariantMap configuration() const
    {
        QVariantMap values{{QStringLiteral("mode"), mode->currentIndex()},
                {QStringLiteral("arguments"), options->text()},
                {QStringLiteral("prefix"), prefix->text()},
                {QStringLiteral("runner"), runner->currentData()},
                {QStringLiteral("steam"), steam->isChecked()},
                {QStringLiteral("desktop"), desktop->isChecked()},
                {QStringLiteral("fullscreen"), fullscreen->isChecked()},
                {QStringLiteral("hud"), hud->isChecked()},
                {QStringLiteral("profile"), profile->currentData()},
                {QStringLiteral("renderer"), renderer->currentData()},
                {QStringLiteral("display"), windowDriver->currentData()},
                {QStringLiteral("vsync"), vsync->currentData()},
                {QStringLiteral("shaderCache"), shaderCache->currentData()},
                {QStringLiteral("noD3d12"), noD3d12->isChecked()},
                {QStringLiteral("version"), version->currentData()},
                {QStringLiteral("sync"), syncMode->currentData()},
                {QStringLiteral("steamAppId"), steamAppId->text()},
                {QStringLiteral("steamOptions"), steamOptions->text()},
                {QStringLiteral("workdir"), workdir->text()},
                {QStringLiteral("environment"), environment->toPlainText()},
                {QStringLiteral("protonLog"), protonLog->isChecked()}};
        size->writeSettings(values);
        fps->writeSettings(values);
        return values;
    }

    void restoreConfiguration(const QVariantMap &values)
    {
        mode->setCurrentIndex(values.value(QStringLiteral("mode")).toInt());
        options->setText(values.value(QStringLiteral("arguments")).toString());
        prefix->setText(values.value(QStringLiteral("prefix")).toString());
        selectValue(runner, values.value(QStringLiteral("runner")));
        steam->setChecked(values.value(QStringLiteral("steam")).toBool());
        const bool full = values.value(QStringLiteral("fullscreen")).toBool();
        desktop->setChecked(full || values.value(QStringLiteral("desktop")).toBool());
        fullscreen->setChecked(full);
        hud->setChecked(values.value(QStringLiteral("hud")).toBool());
        size->restore(values);
        selectValue(profile, values.value(QStringLiteral("profile")));
        selectValue(renderer, values.value(QStringLiteral("renderer")));
        selectValue(windowDriver, values.value(QStringLiteral("display")));
        fps->restore(values);
        selectValue(vsync, values.value(QStringLiteral("vsync")));
        selectValue(shaderCache, values.value(QStringLiteral("shaderCache")));
        noD3d12->setChecked(values.value(QStringLiteral("noD3d12")).toBool());
        selectValue(version, values.value(QStringLiteral("version")));
        selectValue(syncMode, values.value(QStringLiteral("sync")));
        steamAppId->setText(values.value(QStringLiteral("steamAppId")).toString());
        steamOptions->setText(values.value(QStringLiteral("steamOptions")).toString());
        workdir->setText(values.value(QStringLiteral("workdir")).toString());
        environment->setPlainText(values.value(QStringLiteral("environment")).toString());
        protonLog->setChecked(values.value(QStringLiteral("protonLog")).toBool());
        refreshState();
    }

    QString gameKey() const
    {
        if (path->text().trimmed().isEmpty())
            return {};
        return shortcutKey(QFileInfo(path->text().trimmed()));
    }

    void updateProfileState()
    {
        const QString key = gameKey();
        saveGame->setEnabled(!key.isEmpty());
        loadGame->setEnabled(!key.isEmpty() && settings.contains(key));
    }

    void saveGameProfile()
    {
        const QString key = gameKey();
        if (key.isEmpty())
            return;
        auto entry = configuration();
        const QFileInfo file(path->text().trimmed());
        const auto previous = settings.value(key).toMap();
        entry.insert(QStringLiteral("file"), file.canonicalFilePath());
        entry.insert(QStringLiteral("name"),
                     previous.value(QStringLiteral("name"), file.completeBaseName()));
        settings.setValue(key, entry);
        settings.sync();
        refreshLibrary(key);
        updateProfileState();
        status->setText(tr("Ярлык и настройки сохранены в библиотеке."));
    }

    void loadGameProfile()
    {
        const QString key = gameKey();
        if (!key.isEmpty() && settings.contains(key)) {
            restoreConfiguration(settings.value(key).toMap());
            status->setText(tr("Настройки файла загружены."));
        }
    }

    void reloadSettings()
    {
        path->setText(settings.value(QStringLiteral("path")).toString());
        QVariantMap values;
        const auto keys = configuration().keys();
        for (const auto &key : keys) {
            if (settings.contains(key))
                values.insert(key, settings.value(key));
        }
        restoreConfiguration(values);
    }

    void saveSettings()
    {
        settings.setValue(QStringLiteral("path"), path->text());
        const QVariantMap values = configuration();
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            settings.setValue(it.key(), it.value());
    }

    QString currentPrefix() const
    {
        if (!prefix->text().trimmed().isEmpty())
            return prefix->text().trimmed();
        if (steam->isChecked())
            return QStringLiteral("steam");
        return prefixName(QFileInfo(path->text().trimmed()));
    }

    void launchStandaloneSteam(bool useCurrentSettings)
    {
        if (process.state() != QProcess::NotRunning)
            return;
        const auto appIdKey = QStringLiteral("steamAppId");
        if (useCurrentSettings && steamAppId->text().trimmed().isEmpty()) {
            mode->setCurrentIndex(1);
            steam->setChecked(true);
            launch(true);
            return;
        }

        const auto key = QStringLiteral("steamProfile");
        const QVariantMap previous = configuration();
        settings.sync();
        QVariantMap saved = settings.value(key).toMap();
        const QVariantMap defaults{{QStringLiteral("mode"), 1}, {QStringLiteral("steam"), true}};
        if (!saved.value(appIdKey).toString().trimmed().isEmpty()) {
            // Older versions could save the current game's profile as the Steam profile.
            saved = defaults;
            settings.setValue(key, saved);
        }
        restoreConfiguration(saved.isEmpty() ? defaults : saved);
        launch(true, {}, false, false);
        restoreConfiguration(previous);
    }

    void launch(bool onlySteam = false, const QString &tool = {}, bool steamGame = false,
                bool remember = true)
    {
        QStringList args{QStringLiteral("--profile"), profile->currentData().toString()};
        auto option = [&args](const QString &flag, const QString &value,
                              const QString &fallback = QString()) {
            if (!value.isEmpty() && value != fallback)
                args << flag << value;
        };
        const bool windows = mode->currentData().toBool() || !tool.isEmpty() || onlySteam;
        if (windows) {
            args << QStringLiteral("--win");
            if (tool.isEmpty() && (steam->isChecked() || onlySteam)) {
                args << QStringLiteral("--steam");
                for (const QString &argument : QProcess::splitCommand(steamOptions->text())) {
                    if (onlySteam && !steamGame && argument.compare(QStringLiteral("-silent"), Qt::CaseInsensitive) == 0)
                        continue;
                    args << QStringLiteral("--steam-arg=") + argument;
                }
            }
            if (desktop->isChecked())
                args << QStringLiteral("--virtdesk") << QStringLiteral("--resolution")
                     << size->value();
            option(QStringLiteral("--prefix"), tool.isEmpty() ? prefix->text().trimmed() : currentPrefix());
            option(QStringLiteral("--proton"), runner->currentData().toString());
            option(QStringLiteral("--renderer"), renderer->currentData().toString(), QStringLiteral("auto"));
            if (fullscreen->isChecked())
                args << QStringLiteral("--fullscreen");
            else
                option(QStringLiteral("--display"), windowDriver->currentData().toString(), QStringLiteral("auto"));
            option(QStringLiteral("--sync"), syncMode->currentData().toString(), QStringLiteral("auto"));
            option(QStringLiteral("--vsync"), vsync->currentData().toString(), QStringLiteral("auto"));
            option(QStringLiteral("--shader-cache"), shaderCache->currentData().toString(), QStringLiteral("auto"));
            if (fps->value())
                args << QStringLiteral("--fps") << QString::number(fps->value());
            if (noD3d12->isChecked())
                args << QStringLiteral("--no-d3d12");
            if (protonLog->isChecked())
                args << QStringLiteral("--proton-log");
            if (!onlySteam && tool.isEmpty())
                option(QStringLiteral("--win-version"), version->currentData().toString());
            option(QStringLiteral("--wine-tool"), tool);
            if (steamGame)
                option(QStringLiteral("--steam-appid"), steamAppId->text().trimmed());
        }
        if (hud->isChecked())
            args << QStringLiteral("--mangohud");
        option(QStringLiteral("--workdir"), workdir->text().trimmed());
        for (const QString &line : environment->toPlainText().split(u'\n')) {
            if (!line.trimmed().isEmpty())
                args << QStringLiteral("--env") << line;
        }
        if (!onlySteam && tool.isEmpty() && !path->text().trimmed().isEmpty()) {
            args << QStringLiteral("--") << path->text().trimmed();
            args << QProcess::splitCommand(options->text());
        }
        if (remember) {
            if (onlySteam && !steamGame)
                settings.setValue(QStringLiteral("steamProfile"), configuration());
            saveSettings();
        }
        run(args, false);
    }

    void run(const QStringList &args, bool downloader)
    {
        if (process.state() != QProcess::NotRunning)
            return;
        downloading = downloader;
        output->clear();
        status->setText(downloading ? tr("Скачиваю ARM64 Proton…") : tr("Запускаю…"));
        if (downloading)
            tabs->setCurrentWidget(output);
        process.start(command(), args);
        refreshState();
    }

    QSettings settings{QStringLiteral("Vermeer"), QStringLiteral("VermeerRun")};
    QProcess process;
    bool downloading = false;
    QTabWidget *tabs = nullptr;
    QTabWidget *tuningTabs = nullptr;
    QWidget *libraryTab = nullptr;
    QWidget *launchTab = nullptr;
    QListWidget *library = nullptr;
    QLabel *emptyLibrary = nullptr;
    QLineEdit *search = nullptr;
    QPushButton *librarySteam = nullptr;
    QPushButton *addShortcut = nullptr;
    QPushButton *playShortcut = nullptr;
    QPushButton *editShortcut = nullptr;
    QPushButton *renameShortcut = nullptr;
    QPushButton *removeShortcut = nullptr;
    QComboBox *mode = nullptr;
    QComboBox *runner = nullptr;
    QComboBox *profile = nullptr;
    DesktopSize *size = nullptr;
    QComboBox *provider = nullptr;
    QComboBox *renderer = nullptr;
    QComboBox *windowDriver = nullptr;
    QComboBox *vsync = nullptr;
    QComboBox *shaderCache = nullptr;
    QComboBox *version = nullptr;
    QComboBox *syncMode = nullptr;
    FrameLimit *fps = nullptr;
    QCheckBox *steam = nullptr;
    QCheckBox *desktop = nullptr;
    QCheckBox *fullscreen = nullptr;
    QCheckBox *hud = nullptr;
    QCheckBox *noD3d12 = nullptr;
    QCheckBox *protonLog = nullptr;
    QLineEdit *path = nullptr;
    QLineEdit *prefix = nullptr;
    QLineEdit *options = nullptr;
    QLineEdit *tag = nullptr;
    QLineEdit *steamAppId = nullptr;
    QLineEdit *steamOptions = nullptr;
    QLineEdit *workdir = nullptr;
    QPlainTextEdit *environment = nullptr;
    QLabel *installed = nullptr;
    QLabel *status = nullptr;
    QPushButton *steamOnly = nullptr;
    QPushButton *steamLibrary = nullptr;
    QPushButton *saveSteamGame = nullptr;
    QPushButton *saveGame = nullptr;
    QPushButton *loadGame = nullptr;
    QPushButton *diagnostics = nullptr;
    QWidget *wineTools = nullptr;
    QPushButton *start = nullptr;
    QPushButton *stop = nullptr;
    QPushButton *install = nullptr;
    QPlainTextEdit *output = nullptr;
};

int main(int argc, char **argv)
{
    if (argc == 4 && QByteArray(argv[1]) == "--import-shortcut") {
        QCoreApplication app(argc, argv);
        const QFileInfo file(QString::fromLocal8Bit(argv[2]));
        const QString key = shortcutKey(file);
        auto values = QJsonDocument::fromJson(QByteArray(argv[3])).object().toVariantMap();
        if (key.isEmpty() || values.value(QStringLiteral("name")).toString().isEmpty())
            return 2;
        values.insert(QStringLiteral("file"), file.canonicalFilePath());
        QSettings settings(QStringLiteral("Vermeer"), QStringLiteral("VermeerRun"));
        settings.setValue(key, values);
        settings.sync();
        return settings.status() == QSettings::NoError ? 0 : 1;
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Vermeer Run"));
    app.setDesktopFileName(QStringLiteral("vermeer-run"));
    Launcher launcher;
    launcher.show();
    if (app.arguments().size() == 3
        && app.arguments().at(1) == QStringLiteral("--launch-steam-shortcut")) {
        const uint appId = app.arguments().at(2).toUInt();
        if (!appId)
            return 2;
        launcher.playSteamShortcut(appId);
    }
    return app.exec();
}
