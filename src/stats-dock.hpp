#pragma once

#include "base-dock.hpp"

#include <util/platform.h>

class QLabel;
class QTimer;

class StatsDock : public BaseDock {
	Q_OBJECT

public:
	StatsDock(const QString &id, const QString &title, QWidget *parent);
	~StatsDock() override;

	void Shutdown() override;

private:
	struct OutputStats {
		QLabel *status = nullptr;
		QLabel *dropped = nullptr;
		QLabel *bitrate = nullptr;
		uint64_t lastBytes = 0;
		uint64_t lastTime = 0;
	};

	void Update();
	void Reset();
	void UpdateOutput(obs_output_t *output, OutputStats &stats, bool active);

	QTimer *timer;
	os_cpu_usage_info_t *cpuInfo = nullptr;

	QLabel *fps;
	QLabel *cpu;
	QLabel *memory;
	QLabel *disk;
	QLabel *renderTime;
	QLabel *renderLag;
	QLabel *encodeLag;
	OutputStats stream;
	OutputStats record;

	uint32_t firstRendered = 0;
	uint32_t firstLagged = 0;
	uint32_t firstEncoded = 0;
	uint32_t firstSkipped = 0;
};
