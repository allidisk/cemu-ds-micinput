package info.cemu.cemu.settings.audio

import android.Manifest
import android.content.pm.PackageManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.core.content.ContextCompat
import info.cemu.cemu.common.ui.components.Header
import info.cemu.cemu.common.ui.components.ScreenContent
import info.cemu.cemu.common.ui.components.SingleSelection
import info.cemu.cemu.common.ui.components.Slider
import info.cemu.cemu.common.ui.components.Toggle
import info.cemu.cemu.common.ui.localization.tr
import info.cemu.cemu.nativeinterface.NativeSettings

private const val AUDIO_LATENCY_STEPS = 22
private const val AUDIO_VOLUME_STEPS = 19
private const val MICROPHONE_VOLUME_STEPS = 39

@Composable
fun AudioSettingsScreen(navigateBack: () -> Unit) {
    ScreenContent(
        appBarText = tr("Audio settings"),
        navigateBack = navigateBack,
    ) {
        Slider(
            label = tr("Latency"),
            initialValue = NativeSettings::getAudioLatency,
            valueFrom = 0,
            steps = AUDIO_LATENCY_STEPS,
            valueTo = NativeSettings.AUDIO_LATENCY_MS_MAX,
            onValueChange = NativeSettings::setAudioLatency,
            labelFormatter = { "${it}ms" }
        )
        Toggle(
            label = tr("TV"),
            description = tr("Enable audio output for the Wii U TV"),
            initialCheckedState = { NativeSettings.getAudioDeviceEnabled(true) },
            onCheckedChanged = { NativeSettings.setAudioDeviceEnabled(it, true) }
        )
        SingleSelection(
            label = tr("TV channels"),
            initialChoice = { NativeSettings.getAudioDeviceChannels(true) },
            onChoiceChanged = { NativeSettings.setAudioDeviceChannels(it, true) },
            choiceToString = { channelsToString(it) },
            choices = listOf(
                NativeSettings.AudioChannels.MONO,
                NativeSettings.AudioChannels.STEREO,
                NativeSettings.AudioChannels.SURROUND,
            ),
        )
        Slider(
            label = tr("TV volume"),
            initialValue = { NativeSettings.getAudioDeviceVolume(true) },
            valueFrom = NativeSettings.AUDIO_MIN_VOLUME,
            steps = AUDIO_VOLUME_STEPS,
            valueTo = NativeSettings.AUDIO_MAX_VOLUME,
            onValueChange = { NativeSettings.setAudioDeviceVolume(it, true) },
            labelFormatter = { "$it%" }
        )
        Toggle(
            label = tr("Gamepad"),
            description = tr("Enable audio output for the Wii U Gamepad"),
            initialCheckedState = { NativeSettings.getAudioDeviceEnabled(false) },
            onCheckedChanged = { NativeSettings.setAudioDeviceEnabled(it, false) }
        )
        SingleSelection(
            label = tr("Gamepad channels"),
            initialChoice = { NativeSettings.getAudioDeviceChannels(false) },
            onChoiceChanged = { NativeSettings.setAudioDeviceChannels(it, false) },
            choiceToString = { channelsToString(it) },
            choices = listOf(
                NativeSettings.AudioChannels.STEREO,
            ),
        )
        Slider(
            label = tr("Gamepad volume"),
            initialValue = { NativeSettings.getAudioDeviceVolume(false) },
            valueFrom = NativeSettings.AUDIO_MIN_VOLUME,
            steps = AUDIO_VOLUME_STEPS,
            valueTo = NativeSettings.AUDIO_MAX_VOLUME,
            onValueChange = { NativeSettings.setAudioDeviceVolume(it, false) },
            labelFormatter = { "$it%" }
        )
        MicrophoneSettings()
    }
}

@Composable
private fun MicrophoneSettings() {
    val context = LocalContext.current
    var micEnabled by rememberSaveable {
        mutableStateOf(
            NativeSettings.getMicrophoneEnabled() && hasRecordAudioPermission(context)
        )
    }
    val permissionLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        micEnabled = granted
        NativeSettings.setMicrophoneEnabled(granted)
    }

    Header(tr("Gamepad microphone"))
    Toggle(
        label = tr("Use device microphone"),
        description = tr("Use this device's microphone as the Wii U Gamepad microphone"),
        checked = micEnabled,
        onCheckedChanged = { enable ->
            if (enable && !hasRecordAudioPermission(context)) {
                permissionLauncher.launch(Manifest.permission.RECORD_AUDIO)
            } else {
                micEnabled = enable
                NativeSettings.setMicrophoneEnabled(enable)
            }
        },
    )
    Toggle(
        label = tr("Push to talk"),
        description = tr("Only pass microphone audio while the \"blow mic\" button or hotkey is held"),
        initialCheckedState = NativeSettings::getMicrophonePushToTalk,
        onCheckedChanged = NativeSettings::setMicrophonePushToTalk,
        enabled = micEnabled,
    )
    // keyed so the slider re-reads the volume, which is reset to 100% when the mic is first enabled
    key(micEnabled) {
        Slider(
            label = tr("Microphone volume"),
            initialValue = NativeSettings::getMicrophoneVolume,
            valueFrom = NativeSettings.MICROPHONE_MIN_VOLUME,
            steps = MICROPHONE_VOLUME_STEPS,
            valueTo = NativeSettings.MICROPHONE_MAX_VOLUME,
            onValueChange = NativeSettings::setMicrophoneVolume,
            enabled = micEnabled,
            labelFormatter = { "$it%" }
        )
    }
}

private fun hasRecordAudioPermission(context: android.content.Context) =
    ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) ==
            PackageManager.PERMISSION_GRANTED

fun channelsToString(channels: Int) = when (channels) {
    NativeSettings.AudioChannels.MONO -> tr("Mono")
    NativeSettings.AudioChannels.STEREO -> tr("Stereo")
    NativeSettings.AudioChannels.SURROUND -> tr("Surround")
    else -> throw IllegalArgumentException("Invalid channels type: $channels")
}
