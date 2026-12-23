#pragma once

#include "base-dock.hpp"

#include <mutex>

#include <QWidget>

class QTimer;

enum class CanvasTarget {
	Program, /* main output, like a "Program" projector              */
	Preview, /* studio mode preview scene, program when studio is off */
	Source,  /* a given scene or source (looked up by uuid, then name) */
	Canvas,  /* output of an extra canvas (e.g. vertical), by uuid then name */
};

/* Native widget hosting an obs_display, same approach as OBS' own
 * OBSQTDisplay: the display is (re)created whenever the native surface is
 * (re)created, which happens when the dock is floated / re-docked. */
class CanvasDisplay : public QWidget {
	Q_OBJECT

public:
	CanvasDisplay(CanvasTarget target, QWidget *parent);
	~CanvasDisplay() override;

	void SetSource(obs_source_t *source); /* Source target only */
	void SetCanvas(obs_canvas_t *canvas); /* Canvas target only */
	bool HasSource();
	bool HasCanvas();
	void DestroyDisplay();

	QPaintEngine *paintEngine() const override { return nullptr; }

protected:
	bool event(QEvent *event) override;
	bool eventFilter(QObject *obj, QEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void CreateDisplay();
	void ResizeDisplay();
	void WatchWindowHandle();
	static void Render(void *data, uint32_t cx, uint32_t cy);

	CanvasTarget target;
	obs_display_t *display = nullptr;
	QObject *watchedHandle = nullptr;
	bool destroying = false;

	std::mutex sourceMutex;
	OBSWeakSource weakSource;
	OBSWeakCanvas weakCanvas;
	bool showing = false; /* we called obs_source_inc_showing */
};

class CanvasDock : public BaseDock {
	Q_OBJECT

public:
	CanvasDock(const QString &id, const QString &title, CanvasTarget target, const QString &sourceUuid,
		   const QString &sourceName, QWidget *parent);

	void SaveParams(obs_data_t *params) const override;
	void Shutdown() override;

	static const char *TargetToString(CanvasTarget target);
	static CanvasTarget TargetFromString(const char *str);

private:
	void ResolveSource();
	void ResolveCanvas();

	CanvasTarget target;
	QString sourceUuid; /* source, or canvas for the Canvas target */
	QString sourceName;
	CanvasDisplay *display;
	QTimer *resolveTimer = nullptr;
};

/* Keep track of the studio mode preview scene (called from the UI thread on
 * frontend events), read from the graphics thread by Preview canvases. */
void CanvasUpdatePreviewScene();
void CanvasClearPreviewScene();
