import QtQuick
import QtMultimedia
import Kmessaging

// A voice note's player, created on the first play by url (see AudioBox in
// MessageDelegate), so QtMultimedia stays unloaded until it's needed.
MediaPlayer {
    id: mp

    readonly property bool playing: playbackState === MediaPlayer.PlayingState
    readonly property bool stopped: playbackState === MediaPlayer.StoppedState

    signal started()
    signal finished()

    audioOutput: AudioOutput { device: AudioDevices.outputDevice; volume: AudioDevices.gain }

    onPlaybackStateChanged: {
        if (playbackState === MediaPlayer.PlayingState)
            started();
        else if (playbackState === MediaPlayer.StoppedState)
            finished();
    }
}
