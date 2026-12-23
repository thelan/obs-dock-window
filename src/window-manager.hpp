#pragma once

#include <QList>
#include <QObject>
#include <QPointer>

class BaseDock;
class DockWindow;
class QMainWindow;
class QMenu;
class QWidget;

/* Owns every Dock Window, the Tools > Dock Windows submenu and the config
 * file (plugin_config/obs-dock-window/dock-windows.json). */
class DockWindowManager : public QObject {
	Q_OBJECT

public:
	DockWindowManager(QMainWindow *main, QMenu *toolsMenu);
	~DockWindowManager() override;

	void Load();
	void Save();
	void Shutdown();

	const QList<DockWindow *> &Windows() const { return windows; }

	DockWindow *NewWindow(const QString &name);
	DockWindow *NewWindowPrompt(QWidget *parent);
	void RenameWindowPrompt(DockWindow *window);
	void DeleteWindowPrompt(DockWindow *window);
	void SetWindowVisible(DockWindow *window, bool visible);

	/* re-create the dock in the target window (same id, title, params) */
	void MoveDock(DockWindow *from, BaseDock *dock, DockWindow *to);

private:
	DockWindow *MakeWindow(const QString &id, const QString &name);
	void FillToolsMenu();
	QString UniqueName(const QString &base) const;

	QMainWindow *main;
	QPointer<QMenu> toolsMenu;
	QList<DockWindow *> windows;
	bool loaded = false;
	bool shutdown = false;
};
