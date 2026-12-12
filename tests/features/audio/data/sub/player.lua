-- A component in a subfolder (audio_test.cpp, AComponentsPlayerResolvesAgainstItsFolder): its relative source
-- resolves against this folder, in a tail call too (dsl.scriptBound).
return AudioPlayer { "../tone.wav", loop = true }
