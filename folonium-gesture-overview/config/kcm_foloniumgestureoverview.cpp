// SPDX-License-Identifier: MIT
#include <KCModule>
#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QFormLayout>
#include <QSpinBox>

#include <algorithm>

class FoloniumGestureConfig : public KCModule
{
    Q_OBJECT

public:
    explicit FoloniumGestureConfig(QObject *parent, const KPluginMetaData &data)
        : KCModule(qobject_cast<QWidget *>(parent), data)
    {
        auto *form = new QFormLayout(widget());

        m_numbers = new QCheckBox(widget());
        m_titles = new QCheckBox(widget());
        m_cursor = new QCheckBox(widget());
        m_minimized = new QCheckBox(widget());
        m_scratchpad = new QCheckBox(widget());
        m_sharedCenter = new QCheckBox(widget());

        m_padding = new QSpinBox(widget());
        m_padding->setRange(0, 96);
        m_gap = new QSpinBox(widget());
        m_gap->setRange(0, 32);

        m_layout = new QComboBox(widget());
        m_layout->addItem(QStringLiteral("Clock / radial"), QStringLiteral("clock"));
        m_layout->addItem(QStringLiteral("Grid"), QStringLiteral("grid"));

        m_gesture = new QComboBox(widget());
        m_gesture->addItem(QStringLiteral("Full levels and tabs"), QStringLiteral("full"));
        m_gesture->addItem(QStringLiteral("Single desktop level"), QStringLiteral("single"));

        form->addRow(QStringLiteral("Show desktop numbers"), m_numbers);
        form->addRow(QStringLiteral("Show window titles"), m_titles);
        form->addRow(QStringLiteral("Move cursor to selected window"), m_cursor);
        form->addRow(QStringLiteral("Show minimized windows"), m_minimized);
        form->addRow(QStringLiteral("Show scratchpad windows"), m_scratchpad);
        form->addRow(QStringLiteral("All-desktop windows in centre cell"), m_sharedCenter);
        form->addRow(QStringLiteral("Padding around cells"), m_padding);
        form->addRow(QStringLiteral("Gap around windows"), m_gap);
        form->addRow(QStringLiteral("Layout"), m_layout);
        form->addRow(QStringLiteral("Gesture mode"), m_gesture);

        connect(m_numbers, &QCheckBox::toggled, this, [this] { markAsChanged(); });
        connect(m_titles, &QCheckBox::toggled, this, [this] { markAsChanged(); });
        connect(m_cursor, &QCheckBox::toggled, this, [this] { markAsChanged(); });
        connect(m_minimized, &QCheckBox::toggled, this, [this] { markAsChanged(); });
        connect(m_scratchpad, &QCheckBox::toggled, this, [this] { markAsChanged(); });
        connect(m_sharedCenter, &QCheckBox::toggled, this, [this] { markAsChanged(); });
        connect(m_padding, &QSpinBox::valueChanged, this, [this] { markAsChanged(); });
        connect(m_gap, &QSpinBox::valueChanged, this, [this] { markAsChanged(); });
        connect(m_layout, &QComboBox::currentIndexChanged, this, [this] { markAsChanged(); });
        connect(m_gesture, &QComboBox::currentIndexChanged, this, [this] { markAsChanged(); });

        load();
    }

    void load() override
    {
        const KConfigGroup group = configGroup();
        m_numbers->setChecked(group.readEntry(QStringLiteral("ShowDesktopNumbers"), true));
        m_titles->setChecked(group.readEntry(QStringLiteral("ShowWindowTitles"), true));
        m_cursor->setChecked(group.readEntry(QStringLiteral("WarpPointer"), true));
        m_minimized->setChecked(group.readEntry(QStringLiteral("ShowMinimizedWindows"), false));
        m_scratchpad->setChecked(group.readEntry(QStringLiteral("ShowScratchpadWindows"), false));
        m_sharedCenter->setChecked(group.readEntry(QStringLiteral("SharedCenter"), true));
        m_padding->setValue(std::clamp(group.readEntry(QStringLiteral("Padding"), 8), 0, 96));
        m_gap->setValue(std::clamp(group.readEntry(QStringLiteral("WindowGap"), 2), 0, 32));
        m_layout->setCurrentIndex(group.readEntry(QStringLiteral("Layout"), QStringLiteral("clock")) == QStringLiteral("grid") ? 1 : 0);
        m_gesture->setCurrentIndex(group.readEntry(QStringLiteral("GestureMode"), QStringLiteral("full")) == QStringLiteral("single") ? 1 : 0);

        KCModule::load();
        setNeedsSave(false);
    }

    void save() override
    {
        KConfigGroup group = configGroup();
        group.writeEntry(QStringLiteral("ShowDesktopNumbers"), m_numbers->isChecked());
        group.writeEntry(QStringLiteral("ShowWindowTitles"), m_titles->isChecked());
        group.writeEntry(QStringLiteral("WarpPointer"), m_cursor->isChecked());
        group.writeEntry(QStringLiteral("ShowMinimizedWindows"), m_minimized->isChecked());
        group.writeEntry(QStringLiteral("ShowScratchpadWindows"), m_scratchpad->isChecked());
        group.writeEntry(QStringLiteral("SharedCenter"), m_sharedCenter->isChecked());
        group.writeEntry(QStringLiteral("Padding"), m_padding->value());
        group.writeEntry(QStringLiteral("WindowGap"), m_gap->value());
        group.writeEntry(QStringLiteral("Layout"), m_layout->currentData().toString());
        group.writeEntry(QStringLiteral("GestureMode"), m_gesture->currentData().toString());
        group.sync();

        KCModule::save();

        // /KWin reconfigure() only reparses kwinrc; it never calls this
        // effect's reconfigure(). Ask the Effects handler to reconfigure this
        // effect specifically so the change applies immediately (the same
        // call every upstream effect KCM makes on save).
        QDBusMessage message = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"),
            QStringLiteral("/Effects"),
            QStringLiteral("org.kde.kwin.Effects"),
            QStringLiteral("reconfigureEffect"));
        message << QStringLiteral("foloniumgestureoverview");
        QDBusConnection::sessionBus().asyncCall(message);
    }

    void defaults() override
    {
        m_numbers->setChecked(true);
        m_titles->setChecked(true);
        m_cursor->setChecked(true);
        m_minimized->setChecked(false);
        m_scratchpad->setChecked(false);
        m_sharedCenter->setChecked(true);
        m_padding->setValue(8);
        m_gap->setValue(2);
        m_layout->setCurrentIndex(0);
        m_gesture->setCurrentIndex(0);
        KCModule::defaults();
        setNeedsSave(true);
    }

private:
    KConfigGroup configGroup() const
    {
        return KSharedConfig::openConfig(QStringLiteral("kwinrc"))
            ->group(QStringLiteral("Effect-foloniumgestureoverview"));
    }

    QCheckBox *m_numbers = nullptr;
    QCheckBox *m_titles = nullptr;
    QCheckBox *m_cursor = nullptr;
    QCheckBox *m_minimized = nullptr;
    QCheckBox *m_scratchpad = nullptr;
    QCheckBox *m_sharedCenter = nullptr;
    QSpinBox *m_padding = nullptr;
    QSpinBox *m_gap = nullptr;
    QComboBox *m_layout = nullptr;
    QComboBox *m_gesture = nullptr;
};

K_PLUGIN_CLASS_WITH_JSON(FoloniumGestureConfig, "kcm_foloniumgestureoverview.json")

#include "kcm_foloniumgestureoverview.moc"
