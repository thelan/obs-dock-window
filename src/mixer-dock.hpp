#pragma once

#include "base-dock.hpp"

#include <mutex>

#include <QMap>
#include <QWidget>

class QLabel;
class QPushButton;
class QSlider;
class QTimer;
class QVBoxLayout;

/* Simple multi-channel horizontal peak meter */
class MeterWidget : public QWidget {
	Q_OBJECT

public:
	explicit MeterWidget(QWidget *parent);

	void SetLevels(int channels, const float *peakDb);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	int channels = 2;
	float levels[MAX_AUDIO_CHANNELS];
	float holds[MAX_AUDIO_CHANNELS];
};

/* One row of the mixer: name, dB, meter, mute and fader */
class MixerChannel : public QWidget {
	Q_OBJECT

public:
	MixerChannel(obs_source_t *source, QWidget *parent);
	~MixerChannel() override;

	void Tick();      /* ~30 Hz: meter + sync controls from OBS */
	void SyncName();

private:
	static void VolmeterCallback(void *param, const float magnitude[MAX_AUDIO_CHANNELS],
				     const float peak[MAX_AUDIO_CHANNELS], const float inputPeak[MAX_AUDIO_CHANNELS]);

	OBSWeakSource weakSource;
	obs_fader_t *fader = nullptr;
	obs_volmeter_t *volmeter = nullptr;

	QLabel *nameLabel;
	QLabel *dbLabel;
	MeterWidget *meter;
	QPushButton *muteButton;
	QSlider *slider;

	std::mutex peakMutex;
	float peakAcc[MAX_AUDIO_CHANNELS];
	bool peakUpdated = false;
};

class MixerDock : public BaseDock {
	Q_OBJECT

public:
	MixerDock(const QString &id, const QString &title, QWidget *parent);

	void Shutdown() override;

private:
	void RefreshSources();

	QWidget *container;
	QVBoxLayout *list;
	QMap<QString, MixerChannel *> channels; /* key: source uuid */
	QTimer *timer;
	int ticks = 0;
};
