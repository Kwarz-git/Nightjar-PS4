//! Pairing, launch and the stream session.

use std::ffi::{CString, c_int};
use std::path::Path;
use std::sync::Arc;
use std::time::Duration;

use nightjar_core::http::{ClientIdentity, HostClient, LaunchRequest, PairResult};
use nightjar_core::sdp::{COLORSPACE_REC_601, StreamConfig, VIDEO_FORMAT_H264};
use nightjar_core::session::{
    AudioRenderer, AudioSetup, DecodeStatus, HostInfo, Interrupt, Listener, Session, SessionConfig,
    VideoDecoder, VideoSetup,
};
use nightjar_core::video::{Frame, FrameType};

use crate::ffi::{Callbacks, Settings};

const HTTP_PORT: u16 = 47989;

struct Video(Callbacks);

impl VideoDecoder for Video {
    fn setup(&mut self, setup: &VideoSetup) -> Result<(), i32> {
        let code = (self.0.video_setup)(
            self.0.user,
            setup.format,
            setup.width,
            setup.height,
            setup.fps,
        );
        if code == 0 { Ok(()) } else { Err(code) }
    }

    fn submit(&mut self, frame: &Frame) -> DecodeStatus {
        let data = frame.data();
        let key_frame = c_int::from(frame.frame_type == FrameType::Idr);
        if (self.0.video_frame)(self.0.user, data.as_ptr(), data.len(), key_frame) == 0 {
            DecodeStatus::Ok
        } else {
            DecodeStatus::NeedIdr
        }
    }
}

struct Audio(Callbacks);

impl AudioRenderer for Audio {
    fn init(&mut self, setup: &AudioSetup) -> Result<(), i32> {
        let opus = setup.opus;
        let code = (self.0.audio_setup)(
            self.0.user,
            opus.sample_rate as c_int,
            c_int::from(opus.channel_count),
            c_int::from(opus.streams),
            c_int::from(opus.coupled_streams),
            opus.mapping.as_ptr(),
            setup.samples_per_frame as c_int,
        );
        if code == 0 { Ok(()) } else { Err(code) }
    }

    fn play(&mut self, packet: Option<&[u8]>) {
        let (data, length) = packet.map_or((std::ptr::null(), 0), |p| (p.as_ptr(), p.len()));
        (self.0.audio_packet)(self.0.user, data, length);
    }
}

struct Events(Callbacks);

impl Listener for Events {
    fn connection_terminated(&self, error: i32) {
        (self.0.terminated)(self.0.user, error);
    }

    fn log(&self, message: &str) {
        self.0.log(message);
    }
}

fn text(error: impl std::fmt::Display) -> String {
    error.to_string()
}

/// The stored client identity, made and stored on first use.
fn identity(dir: &Path) -> Result<ClientIdentity, String> {
    let read = |name: &str| std::fs::read_to_string(dir.join(name));
    if let (Ok(id), Ok(certificate), Ok(key)) =
        (read("unique_id"), read("client.pem"), read("client.key"))
    {
        return ClientIdentity::from_pem(id.trim(), &certificate, &key).map_err(text);
    }
    let identity = ClientIdentity::generate().map_err(text)?;
    std::fs::create_dir_all(dir).map_err(text)?;
    std::fs::write(dir.join("unique_id"), identity.unique_id()).map_err(text)?;
    std::fs::write(dir.join("client.pem"), identity.certificate_pem()).map_err(text)?;
    std::fs::write(dir.join("client.key"), identity.private_key_pem()).map_err(text)?;
    Ok(identity)
}

fn random<const N: usize>() -> Result<[u8; N], String> {
    let mut bytes = [0; N];
    getrandom::getrandom(&mut bytes).map_err(text)?;
    Ok(bytes)
}

fn four_digit_pin() -> Result<String, String> {
    Ok(format!("{:04}", u32::from_le_bytes(random()?) % 10_000))
}

pub fn connect(settings: &Settings, callbacks: Callbacks) -> Result<Session, String> {
    let dir = Path::new(&settings.data_dir);
    let identity = Arc::new(identity(dir)?);
    let pinned = dir.join(format!("server-{}.pem", settings.address));
    let mut client = HostClient::new(&settings.address, HTTP_PORT, identity).map_err(text)?;
    if let Ok(certificate) = std::fs::read_to_string(&pinned) {
        client = client
            .with_server_certificate_pem(&certificate)
            .map_err(text)?;
    }

    callbacks.log("Looking for the PC");
    let mut info = client
        .server_info(true)
        .map_err(|error| format!("serverinfo: {error} ({error:?})"))?;
    (callbacks.found)(callbacks.user);
    if !info.paired {
        let pin = four_digit_pin()?;
        let shown = CString::new(pin.as_str()).map_err(text)?;
        (callbacks.pin)(callbacks.user, shown.as_ptr());
        match client.pair(&info, &pin).map_err(text)? {
            PairResult::Paired {
                server_certificate_pem,
            } => std::fs::write(&pinned, server_certificate_pem).map_err(text)?,
            other => return Err(format!("Pairing failed: {other:?}")),
        }
        info = client.server_info(true).map_err(text)?;
    }

    let apps = client.app_list(&info.capabilities).map_err(text)?;
    let app = apps
        .iter()
        .find(|app| app.name.eq_ignore_ascii_case(&settings.app))
        .ok_or_else(|| {
            let names: Vec<&str> = apps.iter().map(|app| app.name.as_str()).collect();
            format!(
                "No app \"{}\" on the PC: {}",
                settings.app,
                names.join(", ")
            )
        })?;

    let ri_key = random::<16>()?;
    let ri_key_id = i32::from_be_bytes(random::<4>()?);
    let request = LaunchRequest {
        app_id: app.id,
        app_uuid: app.uuid.clone(),
        width: settings.width as u32,
        height: settings.height as u32,
        fps: settings.fps as u32,
        ri_key,
        ri_key_id,
        gamepad_mask: 1,
        playstation_mask: 1,
        ..Default::default()
    };
    callbacks.log("Starting the app");
    let launched = if info.current_game == 0 {
        client.launch(&request, &info)
    } else if info.current_game == app.id {
        client.resume(&request, &info)
    } else {
        return Err("Another app is running on the PC; quit it first".into());
    }
    .map_err(text)?
    .ok_or("The PC did not start the app")?;

    let mut stream = StreamConfig {
        width: settings.width,
        height: settings.height,
        fps: settings.fps,
        bitrate_kbps: settings.bitrate_kbps,
        supported_video_formats: VIDEO_FORMAT_H264,
        // The matrix the app's scaler converts with.
        color_space: COLORSPACE_REC_601,
        remote_input_aes_key: ri_key,
        ..Default::default()
    };
    stream.remote_input_aes_iv[..4].copy_from_slice(&ri_key_id.to_be_bytes());

    let host = HostInfo {
        address: launched
            .stream_address
            .unwrap_or_else(|| settings.address.clone()),
        app_version: info.app_version.clone().unwrap_or_default(),
        rtsp_session_url: launched.rtsp_session_url,
        server_codec_mode_support: info.trusted_codec_mode_support(),
    };
    let config = SessionConfig {
        stream,
        network_grace: Duration::from_secs(10),
        ..Default::default()
    };
    Session::start(
        &host,
        config,
        Box::new(Video(callbacks)),
        Box::new(Audio(callbacks)),
        Arc::new(Events(callbacks)),
        &Interrupt::default(),
    )
    .map_err(text)
}
