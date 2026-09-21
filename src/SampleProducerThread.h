// src/SampleProducerThread.h
//----------------------------------
// RP Soundboard Source Code
// Copyright (c) 2015 Marius Graefe
// All rights reserved
// Contact: rp_soundboard@mgraefe.de
//----------------------------------


#pragma once

#include <thread>
#include <vector>
#include <functional>

#include "SampleProducer.h"

class SampleBuffer;
class SampleSource;


class SampleProducerThread : public SampleProducer
{
	struct buffer_t
	{
		SampleBuffer* buffer;
		bool enabled;
	};

  public:
	SampleProducerThread();
	void addBuffer(SampleBuffer* buffer, bool enableBuffer = true);
	void remBuffer(SampleBuffer* buffer);
	void setBufferEnabled(SampleBuffer* buffer, bool enabled);
	void start();
	void stop(bool wait = true);
	bool isRunning();
	void setSource(SampleSource* source);

	// Runs func while the producer thread is guaranteed to be idle, i.e. it is not reading from the source or
	// writing into any of the buffers. Used to seek the source and flush the buffers without racing the thread.
	void runExclusive(const std::function<void()>& func);

  private:
	void run();
	void threadFunc();
	bool singleBufferFill();
	void produce(const short* samples, int count) override;

	typedef std::lock_guard<std::mutex> Lock;

	std::thread m_thread;
	SampleSource* volatile m_source;
	std::vector<buffer_t> m_buffers;
	bool m_running;
	volatile bool m_stop;
	std::mutex m_mutex;
};
