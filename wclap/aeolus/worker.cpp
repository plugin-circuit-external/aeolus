// Replaces Source/aeolus/worker.cpp: a page has no threads for it. Whoever finds the worker not running does the work itself.

#include "aeolus/worker.h"

AEOLUS_NAMESPACE_BEGIN

struct Worker::Impl {};

Worker::Worker() = default;
Worker::~Worker() = default;
void Worker::start() {}
void Worker::stop() {}
bool Worker::addJob(Job*) { return false; }
bool Worker::hasPendingJobs() noexcept { return false; }
bool Worker::isRunning() const noexcept { return false; }
void Worker::purge() {}

AEOLUS_NAMESPACE_END
