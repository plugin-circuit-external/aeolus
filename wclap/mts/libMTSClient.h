// In place of ODDSound's library, which looks for a program on the computer: there is never one.

#pragma once

struct MTSClient;

inline MTSClient* MTS_RegisterClient() { return nullptr; }
inline void MTS_DeregisterClient(MTSClient*) {}
inline bool MTS_HasMaster(MTSClient*) { return false; }
inline bool MTS_ShouldFilterNote(MTSClient*, char, char) { return false; }
inline double MTS_NoteToFrequency(MTSClient*, char, char) { return 440.0; }
inline const char* MTS_GetScaleName(MTSClient*) { return ""; }
