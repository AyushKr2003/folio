#pragma once

#include <QList>
#include <QObject>
#include <QString>

typedef struct _GVolume GVolume;
typedef struct _GVolumeMonitor GVolumeMonitor;

// The drives GIO knows, through GVfs's udisks monitor: the list Nautilus
// shows, partitions not mounted yet included (another system's, a USB stick
// just plugged in), and the system's own and hidden ones (EFI, recovery)
// already left out by udisks. Mounting one as it's plugged in is the
// desktop's (omarchy-drive-automount, udiskie, a shell); mounting one to open
// it is the window's Mounter, which can put a passphrase request to the user,
// and letting go of one is Places::eject.
class Drives : public QObject {
    Q_OBJECT

public:
    struct Volume {
        QString name;
        // What finds the volume again: its device, else its UUID, else its name.
        QString id;
        // Where it's mounted; empty while it isn't.
        QString root;
        // While mounted: how it's let go of.
        bool canEject = false;
        bool canUnmount = false;
    };

    explicit Drives(QObject *parent = nullptr);
    ~Drives() override;

    QList<Volume> volumes() const;

    // The volume `id` names, with a reference the caller drops; null when
    // it's gone.
    static GVolume *find(const QString &id);
    static QString idOf(GVolume *volume);
    // What udev found on the block device `name` (sda1, dm-0): its
    // ID_FS_USAGE, "filesystem" or "crypto" (LUKS), say; empty if nothing.
    static QString usageOf(const QString &name);

signals:
    void changed();
    // `root` just went away: whatever shows a folder on it moves out.
    void leaving(const QString &root);

private:
    friend struct DrivesCallbacks;
    GVolumeMonitor *m_monitor = nullptr;
};
