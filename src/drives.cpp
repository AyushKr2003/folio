#include "drives.h"

#include <QFile>
#include <QFileInfo>

// GIO's headers use `signals` as a struct member, which Qt defines as a
// keyword.
#undef signals
#include <gio/gio.h>
#define signals Q_SIGNALS

namespace {

QString take(char *text) {
    const QString s = QString::fromUtf8(text ? text : "");
    g_free(text);
    return s;
}

QString rootOf(GMount *mount) {
    GFile *root = g_mount_get_root(mount);
    const QString path = take(g_file_get_path(root));
    g_object_unref(root);
    return path;
}

} // namespace

struct DrivesCallbacks {
    static void changed(GVolumeMonitor *, gpointer, gpointer data) {
        emit static_cast<Drives *>(data)->changed();
    }

    // Unmounted from anywhere (here, another app, the drive pulled out):
    // nothing should keep showing a folder that's gone.
    static void mountRemoved(GVolumeMonitor *, GMount *mount, gpointer data) {
        auto *self = static_cast<Drives *>(data);
        const QString root = rootOf(mount);
        if (!root.isEmpty())
            emit self->leaving(root);
        emit self->changed();
    }
};

Drives::Drives(QObject *parent) : QObject(parent), m_monitor(g_volume_monitor_get()) {
    // Qt runs on GLib's main loop on Linux, so these arrive on the UI
    // thread, as soon as udisks sees the change.
    for (const char *signal : {"volume-added", "volume-removed", "volume-changed", "mount-added", "mount-changed",
                               "drive-connected", "drive-disconnected", "drive-changed"})
        g_signal_connect(m_monitor, signal, G_CALLBACK(DrivesCallbacks::changed), this);
    g_signal_connect(m_monitor, "mount-removed", G_CALLBACK(DrivesCallbacks::mountRemoved), this);
}

Drives::~Drives() {
    g_signal_handlers_disconnect_by_data(m_monitor, this);
    g_object_unref(m_monitor);
}

QString Drives::idOf(GVolume *volume) {
    // The device first: two disks copied from one image share a filesystem
    // UUID, but never a device while both are connected.
    for (const char *kind : {G_VOLUME_IDENTIFIER_KIND_UNIX_DEVICE, G_VOLUME_IDENTIFIER_KIND_UUID}) {
        const QString id = take(g_volume_get_identifier(volume, kind));
        if (!id.isEmpty())
            return id;
    }
    return take(g_volume_get_name(volume));
}

GVolume *Drives::find(const QString &id) {
    GVolumeMonitor *monitor = g_volume_monitor_get();
    GList *volumes = g_volume_monitor_get_volumes(monitor);
    GVolume *found = nullptr;
    for (GList *l = volumes; l && !found; l = l->next) {
        if (idOf(G_VOLUME(l->data)) == id)
            found = G_VOLUME(g_object_ref(l->data));
    }
    g_list_free_full(volumes, g_object_unref);
    g_object_unref(monitor);
    return found;
}

QList<Drives::Volume> Drives::volumes() const {
    QList<Volume> list;
    GList *volumes = g_volume_monitor_get_volumes(m_monitor);
    for (GList *l = volumes; l; l = l->next) {
        GVolume *volume = G_VOLUME(l->data);
        Volume v{take(g_volume_get_name(volume)), idOf(volume), {}};
        if (GMount *mount = g_volume_get_mount(volume)) {
            v.root = rootOf(mount);
            // What the mount calls itself: its label, else "1.0 TB Volume",
            // never the UUID folder udisks mounts an unlabeled one in.
            const QString name = take(g_mount_get_name(mount));
            if (!name.isEmpty())
                v.name = name;
            v.canEject = g_mount_can_eject(mount);
            v.canUnmount = g_mount_can_unmount(mount);
            g_object_unref(mount);
        } else if (!g_volume_can_mount(volume)) {
            continue;
        }
        list << v;
    }
    g_list_free_full(volumes, g_object_unref);
    return list;
}

QString Drives::usageOf(const QString &name) {
    QFile dev(QStringLiteral("/sys/class/block/%1/dev").arg(name));
    if (!dev.open(QIODevice::ReadOnly))
        return {};
    QFile data(QStringLiteral("/run/udev/data/b%1").arg(QString::fromLatin1(dev.readAll()).trimmed()));
    if (!data.open(QIODevice::ReadOnly))
        return {};
    for (const QByteArray &line : data.readAll().split('\n'))
        if (line.startsWith("E:ID_FS_USAGE="))
            return QString::fromLatin1(line.mid(14));
    return {};
}
