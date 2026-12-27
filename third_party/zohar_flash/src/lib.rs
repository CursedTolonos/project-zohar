use std::any::Any;
use std::borrow::Cow;
use std::collections::HashMap;
use std::ffi::{CStr, OsString, c_char, c_int};
use std::fmt::Write as _;
use std::fs::{self, File};
use std::io::Read;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::Duration;

use async_channel::{Receiver, Sender};
use encoding_rs::Encoding;
use fontdb::{Database, FaceInfo, Family, Query, Source, Style, Weight};
use indexmap::IndexMap;
use ruffle_core::backend::audio::{
    AudioBackend, AudioMixer, AudioMixerProxy, DecodeError, RegisterError, SoundHandle,
    SoundInstanceHandle, SoundStreamInfo, SoundTransform, swf,
};
use ruffle_core::backend::navigator::{
    ErrorResponse, NavigationMethod, NavigatorBackend, NullExecutor, NullSpawner, OwnedFuture,
    Request, SuccessResponse, async_return, create_fetch_error, create_specific_fetch_error,
    resolve_url_with_relative_base_path,
};
use ruffle_core::backend::storage::{MemoryStorageBackend, StorageBackend};
use ruffle_core::backend::ui::{
    DialogResultFuture, FileFilter, FontDefinition, FullscreenError, LanguageIdentifier,
    MouseCursor, MultiDialogResultFuture, US_ENGLISH, UiBackend,
};
use ruffle_core::events::{
    KeyDescriptor, KeyLocation, LogicalKey, MouseButton, MouseWheelDelta, NamedKey, PhysicalKey,
    PlayerEvent, TextControlCode,
};
use ruffle_core::external::FsCommandProvider;
use ruffle_core::font::{DefaultFont, FontFileData, FontQuery};
use ruffle_core::impl_audio_mixer_backend;
use ruffle_core::loader::Error as LoaderError;
use ruffle_core::socket::{ConnectionState, SocketAction, SocketHandle};
use ruffle_core::tag_utils::{SwfMovieData, movie_from_path};
use ruffle_core::{FloatDuration, Player, PlayerBuilder};
use ruffle_render_wgpu::backend::{WgpuRenderBackend, create_wgpu_instance};
use ruffle_render_wgpu::descriptors::Descriptors;
use ruffle_render_wgpu::target::TextureTarget;
use ruffle_render_wgpu::utils::capture_image;
use ruffle_render_wgpu::wgpu;
use ruffle_video_software::backend::SoftwareVideoBackend;
use url::{Host, ParseError, Url};

const ZFL_INTERFACE_VERSION: c_int = 1;
const ZFL_TICK_DIRTY: c_int = 1 << 0;
const ZFL_TICK_QUIT: c_int = 1 << 1;

const ZFL_CURSOR_DEFAULT: c_int = 0;
const ZFL_CURSOR_POINTER: c_int = 1;
const ZFL_CURSOR_TEXT: c_int = 2;

const FALLBACK_CJK_FONT_NAME: &str = "__zohar_fallback_cjk";
const FALLBACK_SANS_FONT_NAME: &str = "__zohar_fallback_sans";

#[repr(C)]
pub struct ZflConfig {
    pub root_dir: *const c_char,
    pub entry_swf: *const c_char,
    pub save_dir: *const c_char,
    pub flashvars: *const c_char,
    pub cjk_font_path: *const c_char,
    pub latin_condensed_font_path: *const c_char,
    pub latin_sans_font_path: *const c_char,
    pub viewport_width: u32,
    pub viewport_height: u32,
    pub scale_factor: f32,
    pub sample_rate: u32,
    pub max_exec_ms: u32,
    pub prefer_software_gpu: c_int,
}

/* ---- Path safety helpers ---- */

fn is_unc_or_device_ns(path: &Path) -> bool {
    #[cfg(windows)]
    {
        use std::path::Prefix;
        if let Some(Component::Prefix(prefix_comp)) = path.components().next() {
            return matches!(
                prefix_comp.kind(),
                Prefix::UNC(..) | Prefix::VerbatimUNC(..) | Prefix::DeviceNS(..)
            );
        }
    }
    #[cfg(not(windows))]
    {
        let _ = path;
    }
    false
}

fn join_relative_normalized(base: &Path, rel: &Path) -> Option<PathBuf> {
    let mut out = base.to_path_buf();
    for comp in rel.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => out.push(".."),
            Component::Normal(part) => out.push(part),
            Component::Prefix(_) | Component::RootDir => return None,
        }
    }
    Some(out)
}

/* ---- Audio backend: pull mixer without any audio device or OS thread ---- */

struct PullAudioBackend {
    mixer: AudioMixer,
    playing: Arc<AtomicBool>,
}

impl PullAudioBackend {
    fn new(sample_rate: u32) -> (Self, AudioMixerProxy, Arc<AtomicBool>) {
        let mixer = AudioMixer::new(2, sample_rate);
        let proxy = mixer.proxy();
        let playing = Arc::new(AtomicBool::new(true));
        (
            Self {
                mixer,
                playing: Arc::clone(&playing),
            },
            proxy,
            playing,
        )
    }
}

impl AudioBackend for PullAudioBackend {
    impl_audio_mixer_backend!(mixer);

    fn play(&mut self) {
        self.playing.store(true, Ordering::Relaxed);
    }

    fn pause(&mut self) {
        self.playing.store(false, Ordering::Relaxed);
    }
}

/* ---- Offline sandboxed NavigatorBackend: strictly confined to root_dir ---- */

struct OfflineNavigatorBackend {
    spawner: NullSpawner,
    root_dir: PathBuf,
    base_dir: PathBuf,
}

impl OfflineNavigatorBackend {
    fn new(root_dir: PathBuf, base_dir: PathBuf, executor: &NullExecutor) -> Self {
        Self {
            spawner: executor.spawner(),
            root_dir,
            base_dir,
        }
    }

    fn confined_path(&self, candidate: &Path) -> Option<PathBuf> {
        if !is_unc_or_device_ns(&self.root_dir) && is_unc_or_device_ns(candidate) {
            return None;
        }
        let canonical = fs::canonicalize(candidate).ok()?;
        if canonical.starts_with(&self.root_dir) && canonical.is_file() {
            Some(canonical)
        } else {
            None
        }
    }
}

struct LocalFileResponse {
    url: String,
    path: PathBuf,
    open_file: Option<File>,
}

impl SuccessResponse for LocalFileResponse {
    fn url(&self) -> Cow<'_, str> {
        Cow::Borrowed(&self.url)
    }

    fn set_url(&mut self, url: String) {
        self.url = url;
    }

    fn body(self: Box<Self>) -> OwnedFuture<Vec<u8>, LoaderError> {
        Box::pin(async move {
            fs::read(self.path).map_err(|e| LoaderError::FetchError(e.to_string()))
        })
    }

    fn text_encoding(&self) -> Option<&'static Encoding> {
        None
    }

    fn status(&self) -> u16 {
        200
    }

    fn redirected(&self) -> bool {
        false
    }

    fn next_chunk(&mut self) -> OwnedFuture<Option<Vec<u8>>, LoaderError> {
        let file = match &mut self.open_file {
            Some(file) => file,
            None => match File::open(&self.path) {
                Ok(file) => self.open_file.insert(file),
                Err(e) => {
                    return Box::pin(async move { Err(LoaderError::FetchError(e.to_string())) });
                }
            },
        };
        let mut buf = vec![0u8; 4096];
        let res = file.read(&mut buf);
        Box::pin(async move {
            match res {
                Ok(n) if n > 0 => {
                    buf.truncate(n);
                    Ok(Some(buf))
                }
                Ok(_) => Ok(None),
                Err(e) => Err(LoaderError::FetchError(e.to_string())),
            }
        })
    }

    fn expected_length(&self) -> Result<Option<u64>, LoaderError> {
        Ok(Some(File::open(&self.path)?.metadata()?.len()))
    }
}

impl NavigatorBackend for OfflineNavigatorBackend {
    fn navigate_to_url(
        &self,
        _url: &str,
        _target: &str,
        _vars_method: Option<(NavigationMethod, IndexMap<String, String>)>,
    ) {
        /* Never open external URLs or make network requests. */
    }

    fn fetch(&self, request: Request) -> OwnedFuture<Box<dyn SuccessResponse>, ErrorResponse> {
        let raw_url = request.url().to_owned();
        let resolved = match self.resolve_url(&raw_url) {
            Ok(u) => u,
            Err(e) => return async_return(Err(create_fetch_error(&raw_url, e))),
        };
        if resolved.scheme() != "file" {
            return async_return(Err(create_specific_fetch_error(
                "Offline mode refuses non-local URL",
                resolved.as_str(),
                "",
            )));
        }
        /* Reject any non-empty host on file:// URLs BEFORE to_file_path() or fs calls
         * so Windows never triggers outbound SMB/DNS queries for UNC paths. */
        if let Some(host) = resolved.host()
            && !matches!(host, Host::Domain(d) if d.is_empty())
        {
            return async_return(Err(create_specific_fetch_error(
                "Offline mode refuses remote file host",
                resolved.as_str(),
                "",
            )));
        }
        let mut file_url = resolved.clone();
        file_url.set_query(None);
        file_url.set_fragment(None);
        let Some(path) = file_url.to_file_path().ok() else {
            return async_return(Err(create_specific_fetch_error(
                "Invalid local file URL",
                resolved.as_str(),
                "",
            )));
        };
        let Some(safe_path) = self.confined_path(&path) else {
            return async_return(Err(create_specific_fetch_error(
                "Path outside sandbox",
                resolved.as_str(),
                "",
            )));
        };
        Box::pin(async move {
            let resp: Box<dyn SuccessResponse> = Box::new(LocalFileResponse {
                url: resolved.to_string(),
                path: safe_path,
                open_file: None,
            });
            Ok(resp)
        })
    }

    fn resolve_url(&self, url: &str) -> Result<Url, ParseError> {
        resolve_url_with_relative_base_path(self, self.base_dir.clone(), url)
    }

    fn spawn_future(&mut self, future: OwnedFuture<(), LoaderError>) {
        self.spawner.spawn_local(future);
    }

    fn pre_process_url(&self, url: Url) -> Url {
        url
    }

    fn connect_socket(
        &mut self,
        _host: String,
        _port: u16,
        _timeout: Duration,
        handle: SocketHandle,
        _receiver: Receiver<Vec<u8>>,
        sender: Sender<SocketAction>,
    ) {
        let _ = sender.try_send(SocketAction::Connect(handle, ConnectionState::Failed));
    }
}

/* ---- Local disk storage for SharedObject (.sol) ---- */

struct DiskStorageBackend {
    base_dir: PathBuf,
}

fn is_windows_reserved_stem(stem: &str) -> bool {
    let upper = stem.to_ascii_uppercase();
    matches!(
        upper.as_str(),
        "CON"
            | "PRN"
            | "AUX"
            | "NUL"
            | "COM1"
            | "COM2"
            | "COM3"
            | "COM4"
            | "COM5"
            | "COM6"
            | "COM7"
            | "COM8"
            | "COM9"
            | "LPT1"
            | "LPT2"
            | "LPT3"
            | "LPT4"
            | "LPT5"
            | "LPT6"
            | "LPT7"
            | "LPT8"
            | "LPT9"
    )
}

fn encode_storage_component(raw: &str) -> String {
    let mut encoded = String::with_capacity(raw.len());
    let bytes = raw.as_bytes();
    for (idx, &b) in bytes.iter().enumerate() {
        let is_trailing_dot = b == b'.' && idx + 1 == bytes.len();
        if (b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.')) && !is_trailing_dot {
            encoded.push(b as char);
        } else {
            let _ = write!(encoded, "%{b:02X}");
        }
    }
    if encoded == "." || encoded == ".." {
        encoded = encoded.replace('.', "%2E");
    }
    let stem = encoded.split('.').next().unwrap_or("");
    if is_windows_reserved_stem(stem) {
        encoded.insert(0, '_');
    }
    encoded
}

impl DiskStorageBackend {
    fn new(base_dir: PathBuf) -> Self {
        let _ = fs::create_dir_all(&base_dir);
        Self { base_dir }
    }

    fn path_for_key(&self, name: &str) -> Option<PathBuf> {
        let mut safe = PathBuf::new();
        for comp in Path::new(name).components() {
            if let Component::Normal(part) = comp {
                let s = part.to_string_lossy();
                let cleaned = encode_storage_component(&s);
                if !cleaned.is_empty() {
                    safe.push(cleaned);
                }
            }
        }
        if safe.as_os_str().is_empty() {
            return None;
        }
        let mut full: OsString = self.base_dir.join(safe).into_os_string();
        full.push(".sol");
        Some(PathBuf::from(full))
    }
}

impl StorageBackend for DiskStorageBackend {
    fn get(&self, name: &str) -> Option<Vec<u8>> {
        let path = self.path_for_key(name)?;
        fs::read(path).ok()
    }

    fn put(&mut self, name: &str, value: &[u8]) -> bool {
        let Some(path) = self.path_for_key(name) else {
            return false;
        };
        if let Some(parent) = path.parent() {
            let _ = fs::create_dir_all(parent);
        }
        let mut tmp_os = path.as_os_str().to_os_string();
        tmp_os.push(".tmp");
        let tmp_path = PathBuf::from(tmp_os);
        if fs::write(&tmp_path, value).is_err() {
            let _ = fs::remove_file(&tmp_path);
            return false;
        }
        if fs::rename(&tmp_path, &path).is_err() {
            let _ = fs::remove_file(&tmp_path);
            return false;
        }
        true
    }

    fn remove_key(&mut self, name: &str) {
        if let Some(path) = self.path_for_key(name) {
            let _ = fs::remove_file(path);
        }
    }
}

/* ---- FSCommand handler: only allow quit ---- */

struct SafeFsCommandProvider {
    quit_requested: Arc<AtomicBool>,
}

impl FsCommandProvider for SafeFsCommandProvider {
    fn on_fs_command(&self, command: &str, _args: &str) -> bool {
        if command.eq_ignore_ascii_case("quit") {
            self.quit_requested.store(true, Ordering::Relaxed);
            true
        } else {
            false
        }
    }
}

/* ---- UI & Font backend (pure Rust fontdb + bundled/system JP & EN fallbacks) ---- */

static SYSTEM_FONT_DB: OnceLock<Database> = OnceLock::new();
static FONT_FILE_CACHE: OnceLock<Mutex<HashMap<PathBuf, Arc<Vec<u8>>>>> = OnceLock::new();

fn system_font_db() -> &'static Database {
    SYSTEM_FONT_DB.get_or_init(|| {
        let mut db = Database::new();
        db.load_system_fonts();
        db
    })
}

fn load_cached_font_bytes(path: &Path) -> Option<Arc<Vec<u8>>> {
    let cache = FONT_FILE_CACHE.get_or_init(|| Mutex::new(HashMap::new()));
    if let Ok(guard) = cache.lock()
        && let Some(bytes) = guard.get(path)
    {
        return Some(Arc::clone(bytes));
    }
    let bytes = fs::read(path).ok()?;
    if bytes.is_empty() {
        return None;
    }
    let shared = Arc::new(bytes);
    if let Ok(mut guard) = cache.lock() {
        guard.insert(path.to_path_buf(), Arc::clone(&shared));
    }
    Some(shared)
}

struct SharedUiState {
    cursor: AtomicI32,
    mouse_visible: AtomicBool,
    missing_cjk_font: AtomicBool,
}

#[derive(Clone)]
struct BundledFont {
    data: Arc<Vec<u8>>,
    index: u32,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum PrimaryFontKind {
    None,
    Cjk,
    BundledLatinSans,
    Other,
}

struct ZoharUiBackend {
    state: Arc<SharedUiState>,
    local_font_db: Database,
    cjk_font: Option<BundledFont>,
    latin_condensed_font: Option<BundledFont>,
    latin_sans_font: Option<BundledFont>,
}

fn load_bundled_font(path: Option<&Path>) -> Option<BundledFont> {
    let data = load_cached_font_bytes(path?)?;
    Some(BundledFont { data, index: 0 })
}

fn is_japanese_font_name(name: &str) -> bool {
    let lower = name.trim().to_lowercase();
    lower.contains("_ゴシック")
        || lower.contains("_明朝")
        || lower.contains("_等幅")
        || lower.contains("ゴシック")
        || lower.contains("ヒラギノ")
        || lower.contains("新ゴ")
        || lower.contains("明朝")
        || lower.contains("メイリオ")
        || lower.contains("小塚")
        || lower.contains("游")
        || lower.contains("平成")
        || lower.contains("hg丸ゴ")
        || lower.contains("osaka")
        || lower.contains("meiryo")
        || lower.contains("kozuka")
        || lower.contains("yu gothic")
        || lower.contains("yugothic")
        || lower.contains("yu mincho")
        || lower.contains("yumincho")
        || lower.contains("ms pgothic")
        || lower.contains("ms gothic")
        || lower.contains("ms ui gothic")
        || lower.contains("ms mincho")
        || lower.contains("ms pmincho")
        || lower.contains("mspgothic")
        || lower.contains("msgothic")
        || lower.contains("hiragino")
        || lower.contains("noto sans jp")
        || lower.contains("noto sans cjk jp")
        || lower.contains("kosugi")
        || lower.contains("m plus")
}

fn is_condensed_latin_name(name: &str) -> bool {
    let lower = name.trim().to_lowercase();
    lower.contains("narrow") || lower.contains("condensed")
}

fn is_monospace_font_name(name: &str) -> bool {
    let lower = name.trim().to_lowercase();
    lower == "_typewriter"
        || lower.contains("mono")
        || lower.contains("console")
        || lower.contains("courier")
        || lower.contains("ocr a")
}

fn is_serif_font_name(name: &str) -> bool {
    let lower = name.trim().to_lowercase();
    lower == "_serif"
        || (lower.contains("serif") && !lower.contains("sans"))
        || lower.contains("times")
        || lower.contains("georgia")
}

const CJK_GOTHIC_CANDIDATES: &[&str] = &[
    "Noto Sans CJK JP",
    "Noto Sans JP",
    "BIZ UDPGothic",
    "Yu Gothic",
    "YuGothic",
    "Meiryo",
    "Hiragino Kaku Gothic Pro",
    "Hiragino Kaku Gothic ProN",
    "Hiragino Sans",
    "MS PGothic",
    "MS Gothic",
    "IPAPGothic",
    "IPAGothic",
    "TakaoPGothic",
    "VL PGothic",
    "VL Gothic",
    "Kosugi",
    "M PLUS 1p",
    "Droid Sans Fallback",
];

const MONO_CANDIDATES: &[&str] = &[
    "Lucida Console",
    "OCR A Extended",
    "Consolas",
    "DejaVu Sans Mono",
    "Liberation Mono",
    "Noto Sans Mono",
    "Menlo",
    "Courier New",
];

const SERIF_CANDIDATES: &[&str] = &[
    "Georgia",
    "Times New Roman",
    "Liberation Serif",
    "Noto Serif",
    "DejaVu Serif",
];

const SANS_CANDIDATES: &[&str] = &[
    "Calibri",
    "Arial",
    "Liberation Sans",
    "Noto Sans",
    "DejaVu Sans",
    "Helvetica Neue",
    "Helvetica",
    "Segoe UI",
];

fn query_family_ci_in_db<'a>(
    db: &'a Database,
    name: &str,
    weight: Weight,
    style: Style,
) -> Option<&'a FaceInfo> {
    let needle = name.trim().to_lowercase();
    let canonical = db.faces().find_map(|face| {
        face.families
            .iter()
            .find(|(fam, _)| fam.trim().to_lowercase() == needle)
            .map(|(fam, _)| fam.clone())
    })?;
    let q = Query {
        families: &[Family::Name(&canonical)],
        weight,
        style,
        ..Default::default()
    };
    db.query(&q).and_then(|id| db.face(id))
}

impl ZoharUiBackend {
    fn new(
        state: Arc<SharedUiState>,
        cjk_path: Option<&Path>,
        condensed_path: Option<&Path>,
        sans_path: Option<&Path>,
        root_dir: &Path,
    ) -> Self {
        /* Warm the process-wide system font database once; only scan root_dir per player. */
        let _ = system_font_db();
        let mut local_font_db = Database::new();
        local_font_db.load_fonts_dir(root_dir);

        let cjk_font = load_bundled_font(cjk_path);
        let latin_condensed_font = load_bundled_font(condensed_path);
        let latin_sans_font = load_bundled_font(sans_path);

        Self {
            state,
            local_font_db,
            cjk_font,
            latin_condensed_font,
            latin_sans_font,
        }
    }

    fn face_to_definition(
        &self,
        requested_name: &str,
        is_bold: bool,
        is_italic: bool,
        face: &FaceInfo,
    ) -> Option<FontDefinition<'static>> {
        match &face.source {
            Source::File(path) => {
                let bytes = load_cached_font_bytes(path)?;
                let shared: Arc<dyn AsRef<[u8]>> = bytes;
                Some(FontDefinition::FontFile {
                    name: requested_name.to_owned(),
                    is_bold,
                    is_italic,
                    data: FontFileData::new_shared(shared),
                    index: face.index,
                })
            }
            Source::Binary(bin) => {
                let shared: Arc<dyn AsRef<[u8]>> = bin.clone();
                Some(FontDefinition::FontFile {
                    name: requested_name.to_owned(),
                    is_bold,
                    is_italic,
                    data: FontFileData::new_shared(shared),
                    index: face.index,
                })
            }
        }
    }

    fn query_family_ci(&self, name: &str, weight: Weight, style: Style) -> Option<&FaceInfo> {
        query_family_ci_in_db(&self.local_font_db, name, weight, style)
            .or_else(|| query_family_ci_in_db(system_font_db(), name, weight, style))
    }

    fn query_candidates(&self, names: &[&str], weight: Weight, style: Style) -> Option<&FaceInfo> {
        for &cand in names {
            if let Some(face) = self.query_family_ci(cand, weight, style) {
                return Some(face);
            }
        }
        None
    }

    fn bundled_def(
        &self,
        requested_name: &str,
        is_bold: bool,
        is_italic: bool,
        font: &BundledFont,
    ) -> FontDefinition<'static> {
        let shared: Arc<dyn AsRef<[u8]>> = font.data.clone();
        FontDefinition::FontFile {
            name: requested_name.to_owned(),
            is_bold,
            is_italic,
            data: FontFileData::new_shared(shared),
            index: font.index,
        }
    }

    fn load_primary_device_font(
        &self,
        query: &FontQuery,
        register: &mut dyn FnMut(FontDefinition),
    ) -> PrimaryFontKind {
        let weight = if query.is_bold {
            Weight::BOLD
        } else {
            Weight::NORMAL
        };
        let style = if query.is_italic {
            Style::Italic
        } else {
            Style::Normal
        };
        let requested = query.name.as_str();
        let trimmed = requested.trim();

        /* 1. Exact case-insensitive match against installed / drop-in fonts. */
        if !trimmed.starts_with('_')
            && let Some(face) = self.query_family_ci(trimmed, weight, style)
            && let Some(def) =
                self.face_to_definition(requested, query.is_bold, query.is_italic, face)
        {
            register(def);
            return PrimaryFontKind::Other;
        }

        /* 2. Japanese Gothic / CJK fonts and Flash's generic `_sans` default font:
         * Ruffle's Library::default_font() uses only the first font from load_device_font()
         * without calling sort_device_fonts(), so `_sans` must cover both Latin and CJK
         * (MPLUS1p-Regular.ttf covers Latin + Kana + Kanji) to avoid tofu on JP text. */
        if is_japanese_font_name(trimmed) || trimmed.eq_ignore_ascii_case("_sans") {
            if let Some(bundled) = &self.cjk_font {
                register(self.bundled_def(requested, query.is_bold, query.is_italic, bundled));
                return PrimaryFontKind::Cjk;
            }
            if let Some(face) = self.query_candidates(CJK_GOTHIC_CANDIDATES, weight, style)
                && let Some(def) =
                    self.face_to_definition(requested, query.is_bold, query.is_italic, face)
            {
                register(def);
                return PrimaryFontKind::Cjk;
            }
            if is_japanese_font_name(trimmed) {
                self.state.missing_cjk_font.store(true, Ordering::Relaxed);
            }
        }

        /* 3. Condensed Latin fonts (e.g. Arial Narrow): use bundled SairaSemiCondensed
         * before generic wide sans-serif so fixed-width DefineEditText boxes do not clip. */
        if is_condensed_latin_name(trimmed)
            && let Some(bundled) = &self.latin_condensed_font
        {
            register(self.bundled_def(requested, query.is_bold, query.is_italic, bundled));
            return PrimaryFontKind::Other;
        }

        /* 4. Monospace fonts (OCR A Extended, Lucida Console, _typewriter). */
        if is_monospace_font_name(trimmed)
            && let Some(face) = self.query_candidates(MONO_CANDIDATES, weight, style)
            && let Some(def) =
                self.face_to_definition(requested, query.is_bold, query.is_italic, face)
        {
            register(def);
            return PrimaryFontKind::Other;
        }

        /* 5. Serif fonts (_serif, Georgia, Times New Roman). */
        if is_serif_font_name(trimmed)
            && let Some(face) = self.query_candidates(SERIF_CANDIDATES, weight, style)
            && let Some(def) =
                self.face_to_definition(requested, query.is_bold, query.is_italic, face)
        {
            register(def);
            return PrimaryFontKind::Other;
        }

        /* 6. General Latin sans-serif fallback (system -> bundled Questrial -> bundled CJK). */
        if let Some(face) = self.query_candidates(SANS_CANDIDATES, weight, style)
            && let Some(def) =
                self.face_to_definition(requested, query.is_bold, query.is_italic, face)
        {
            register(def);
            return PrimaryFontKind::Other;
        }
        if let Some(bundled) = &self.latin_sans_font {
            register(self.bundled_def(requested, query.is_bold, query.is_italic, bundled));
            return PrimaryFontKind::BundledLatinSans;
        }
        if let Some(bundled) = &self.cjk_font {
            register(self.bundled_def(requested, query.is_bold, query.is_italic, bundled));
            return PrimaryFontKind::Cjk;
        }
        PrimaryFontKind::None
    }
}

impl UiBackend for ZoharUiBackend {
    fn mouse_visible(&self) -> bool {
        self.state.mouse_visible.load(Ordering::Relaxed)
    }

    fn set_mouse_visible(&mut self, visible: bool) {
        self.state.mouse_visible.store(visible, Ordering::Relaxed);
    }

    fn set_mouse_cursor(&mut self, cursor: MouseCursor) {
        let code = match cursor {
            MouseCursor::Hand | MouseCursor::Grab => ZFL_CURSOR_POINTER,
            MouseCursor::IBeam => ZFL_CURSOR_TEXT,
            MouseCursor::Arrow => ZFL_CURSOR_DEFAULT,
        };
        self.state.cursor.store(code, Ordering::Relaxed);
    }

    fn clipboard_content(&mut self) -> String {
        String::new()
    }

    fn set_clipboard_content(&mut self, _content: String) {}

    fn set_fullscreen(&mut self, _is_full: bool) -> Result<(), FullscreenError> {
        Ok(())
    }

    fn display_root_movie_download_failed_message(&self, _invalid_swf: bool, _err: String) {}
    fn message(&self, _message: &str) {}
    fn open_virtual_keyboard(&self) {}
    fn close_virtual_keyboard(&self) {}
    fn language(&self) -> LanguageIdentifier {
        US_ENGLISH.clone()
    }
    fn display_unsupported_video(&self, _url: Url) {}

    fn load_device_font(&self, query: &FontQuery, register: &mut dyn FnMut(FontDefinition)) {
        let _ = self.load_primary_device_font(query, register);
    }

    fn sort_device_fonts(
        &self,
        query: &FontQuery,
        register: &mut dyn FnMut(FontDefinition),
    ) -> Vec<FontQuery> {
        let weight = if query.is_bold {
            Weight::BOLD
        } else {
            Weight::NORMAL
        };
        let style = if query.is_italic {
            Style::Italic
        } else {
            Style::Normal
        };

        let mut chain = Vec::new();
        let primary = self.load_primary_device_font(query, register);
        if primary != PrimaryFontKind::None {
            chain.push(query.clone());
        }

        /* Append CJK fallback (bundled MPLUS1p or system Gothic) so Latin device fonts
         * render Japanese glyphs cleanly without missing-glyph tofu boxes. */
        if primary != PrimaryFontKind::Cjk {
            if let Some(bundled) = &self.cjk_font {
                register(self.bundled_def(
                    FALLBACK_CJK_FONT_NAME,
                    query.is_bold,
                    query.is_italic,
                    bundled,
                ));
                chain.push(FontQuery::new(
                    query.font_type,
                    FALLBACK_CJK_FONT_NAME.to_owned(),
                    query.is_bold,
                    query.is_italic,
                ));
            } else if let Some(face) = self.query_candidates(CJK_GOTHIC_CANDIDATES, weight, style)
                && let Some(def) = self.face_to_definition(
                    FALLBACK_CJK_FONT_NAME,
                    query.is_bold,
                    query.is_italic,
                    face,
                )
            {
                register(def);
                chain.push(FontQuery::new(
                    query.font_type,
                    FALLBACK_CJK_FONT_NAME.to_owned(),
                    query.is_bold,
                    query.is_italic,
                ));
            }
        }

        /* If primary was CJK, also append a Latin sans fallback for extended Latin symbols. */
        if primary == PrimaryFontKind::Cjk {
            if let Some(bundled) = &self.latin_sans_font {
                register(self.bundled_def(
                    FALLBACK_SANS_FONT_NAME,
                    query.is_bold,
                    query.is_italic,
                    bundled,
                ));
                chain.push(FontQuery::new(
                    query.font_type,
                    FALLBACK_SANS_FONT_NAME.to_owned(),
                    query.is_bold,
                    query.is_italic,
                ));
            } else if let Some(face) = self.query_candidates(SANS_CANDIDATES, weight, style)
                && let Some(def) = self.face_to_definition(
                    FALLBACK_SANS_FONT_NAME,
                    query.is_bold,
                    query.is_italic,
                    face,
                )
            {
                register(def);
                chain.push(FontQuery::new(
                    query.font_type,
                    FALLBACK_SANS_FONT_NAME.to_owned(),
                    query.is_bold,
                    query.is_italic,
                ));
            }
        }

        chain
    }

    fn display_file_open_dialog(&mut self, _filters: Vec<FileFilter>) -> Option<DialogResultFuture> {
        None
    }

    fn display_file_open_dialog_multiple(
        &mut self,
        _filters: Vec<FileFilter>,
    ) -> Option<MultiDialogResultFuture> {
        None
    }

    fn display_file_save_dialog(
        &mut self,
        _file_name: String,
        _title: String,
    ) -> Option<DialogResultFuture> {
        None
    }

    fn close_file_dialog(&mut self) {}
}

/* ---- wgpu offscreen device setup with MemoryHints::MemoryUsage ---- */

fn try_create_backend_with_options(
    backends: wgpu::Backends,
    backend_options: wgpu::BackendOptions,
    width: u32,
    height: u32,
    prefer_software: bool,
) -> Result<WgpuRenderBackend<TextureTarget>, String> {
    let instance = create_wgpu_instance(backends, backend_options, None);

    let try_adapter = |force_fallback: bool| {
        futures::executor::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions {
            power_preference: wgpu::PowerPreference::LowPower,
            compatible_surface: None,
            force_fallback_adapter: force_fallback,
            apply_limit_buckets: false,
        }))
    };

    let adapter = if prefer_software {
        try_adapter(true).or_else(|_| try_adapter(false))
    } else {
        try_adapter(false).or_else(|_| try_adapter(true))
    }
    .map_err(|e| format!("no compatible graphics adapter for Flash renderer: {e}"))?;

    let mut limits = wgpu::Limits::downlevel_webgl2_defaults();
    limits = limits.using_resolution(adapter.limits());
    limits = limits.using_alignment(adapter.limits());
    limits.max_uniform_buffer_binding_size = adapter.limits().max_uniform_buffer_binding_size;
    limits.max_inter_stage_shader_variables = adapter.limits().max_inter_stage_shader_variables;
    limits.max_color_attachments = 4;

    let optional_features = wgpu::Features::TEXTURE_ADAPTER_SPECIFIC_FORMAT_FEATURES
        | wgpu::Features::TEXTURE_COMPRESSION_BC
        | wgpu::Features::FLOAT32_FILTERABLE;
    let features = optional_features & adapter.features();

    let (device, queue) = futures::executor::block_on(adapter.request_device(
        &wgpu::DeviceDescriptor {
            label: Some("zohar-flash"),
            required_features: features,
            required_limits: limits,
            memory_hints: wgpu::MemoryHints::MemoryUsage,
            trace: wgpu::Trace::Off,
            experimental_features: wgpu::ExperimentalFeatures::disabled(),
        },
    ))
    .map_err(|e| format!("failed to create Flash graphics device: {e}"))?;

    let descriptors = Arc::new(Descriptors::new(instance, adapter, device, queue));
    let target = TextureTarget::new(&descriptors.device, (width.max(1), height.max(1)))
        .map_err(|e| e.to_string())?;
    WgpuRenderBackend::new(descriptors, target).map_err(|e| e.to_string())
}

fn create_offscreen_backend(
    width: u32,
    height: u32,
    prefer_software: bool,
) -> Result<WgpuRenderBackend<TextureTarget>, String> {
    #[cfg(target_os = "windows")]
    {
        let backends = wgpu::Backends::DX12 | wgpu::Backends::VULKAN;
        let bundled_dxc = std::env::current_exe()
            .ok()
            .and_then(|exe| exe.parent().map(|dir| dir.join("dxcompiler.dll")))
            .filter(|p| p.is_file())
            .and_then(|p| p.to_str().map(str::to_owned));

        if let Some(dxc_path) = bundled_dxc {
            let dxc_opts = wgpu::BackendOptions {
                dx12: wgpu::Dx12BackendOptions {
                    shader_compiler: wgpu::Dx12Compiler::DynamicDxc { dxc_path },
                    ..Default::default()
                },
                ..Default::default()
            };
            if let Ok(backend) =
                try_create_backend_with_options(backends, dxc_opts, width, height, prefer_software)
            {
                return Ok(backend);
            }
        }

        let fxc_opts = wgpu::BackendOptions {
            dx12: wgpu::Dx12BackendOptions {
                shader_compiler: wgpu::Dx12Compiler::Fxc,
                ..Default::default()
            },
            ..Default::default()
        };
        try_create_backend_with_options(backends, fxc_opts, width, height, prefer_software)
    }

    #[cfg(target_os = "macos")]
    {
        try_create_backend_with_options(
            wgpu::Backends::METAL,
            wgpu::BackendOptions::default(),
            width,
            height,
            prefer_software,
        )
    }

    #[cfg(not(any(target_os = "windows", target_os = "macos")))]
    {
        try_create_backend_with_options(
            wgpu::Backends::VULKAN,
            wgpu::BackendOptions::default(),
            width,
            height,
            prefer_software,
        )
        .or_else(|_| {
            try_create_backend_with_options(
                wgpu::Backends::VULKAN | wgpu::Backends::GL,
                wgpu::BackendOptions::default(),
                width,
                height,
                prefer_software,
            )
        })
    }
}

/* ---- Main opaque player handle ---- */

struct PlayerState {
    player: Arc<Mutex<Player>>,
    executor: NullExecutor,
    viewport_width: u32,
    viewport_height: u32,
    scale_factor: f64,
    dirty: bool,
}

pub struct ZflPlayer {
    state: Mutex<PlayerState>,
    audio: AudioMixerProxy,
    audio_playing: Arc<AtomicBool>,
    ui_state: Arc<SharedUiState>,
    quit_requested: Arc<AtomicBool>,
    stage_width: f32,
    stage_height: f32,
    frame_rate: f32,
    max_texture_dimension_2d: u32,
}

fn c_path_opt(ptr: *const c_char) -> Option<PathBuf> {
    if ptr.is_null() {
        return None;
    }
    let bytes = unsafe { CStr::from_ptr(ptr) }.to_bytes();
    if bytes.is_empty() {
        return None;
    }
    #[cfg(unix)]
    {
        use std::ffi::OsStr;
        use std::os::unix::ffi::OsStrExt;
        Some(PathBuf::from(OsStr::from_bytes(bytes)))
    }
    #[cfg(not(unix))]
    {
        let s = std::str::from_utf8(bytes).ok()?;
        Some(PathBuf::from(s))
    }
}

fn c_str_opt(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    let s = unsafe { CStr::from_ptr(ptr) }.to_str().ok()?;
    if s.is_empty() {
        None
    } else {
        Some(s.to_owned())
    }
}

fn write_error(out: *mut c_char, cap: usize, msg: &str) {
    if out.is_null() || cap == 0 {
        return;
    }
    let n = msg.floor_char_boundary(cap - 1);
    let bytes = msg.as_bytes();
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out as *mut u8, n);
        *out.add(n) = 0;
    }
}

fn parse_flashvars(query: &str) -> Vec<(String, String)> {
    url::form_urlencoded::parse(query.as_bytes())
        .map(|(k, v)| (k.into_owned(), v.into_owned()))
        .collect()
}

fn create_inner(cfg: &ZflConfig) -> Result<ZflPlayer, String> {
    let root_raw = c_path_opt(cfg.root_dir).ok_or_else(|| "missing root_dir".to_owned())?;
    let entry_raw = c_path_opt(cfg.entry_swf).ok_or_else(|| "missing entry_swf".to_owned())?;

    let root_dir = fs::canonicalize(&root_raw)
        .map_err(|e| format!("invalid root_dir '{}': {e}", root_raw.display()))?;
    if !root_dir.is_dir() {
        return Err("root_dir is not a directory".to_owned());
    }
    if is_unc_or_device_ns(&root_dir) {
        return Err("UNC/network root_dir is not supported in offline mode".to_owned());
    }

    /* Join relative entry_swf onto the non-canonicalized root_raw (normalizing `/` and `\`
     * components) BEFORE canonicalizing, because on Windows fs::canonicalize returns a `\\?\`
     * verbatim path where forward slashes are not normalized. */
    let entry_joined = if entry_raw.is_absolute() || entry_raw.has_root() {
        entry_raw.clone()
    } else {
        join_relative_normalized(&root_raw, &entry_raw)
            .ok_or_else(|| "invalid relative entry_swf".to_owned())?
    };
    if is_unc_or_device_ns(&entry_joined) {
        return Err("entry_swf escapes root_dir sandbox".to_owned());
    }
    let entry_path = fs::canonicalize(&entry_joined)
        .map_err(|e| format!("cannot open entry SWF '{}': {e}", entry_raw.display()))?;
    if !entry_path.starts_with(&root_dir) || !entry_path.is_file() {
        return Err("entry_swf escapes root_dir sandbox".to_owned());
    }
    let base_dir = entry_path.parent().unwrap_or(&root_dir).to_path_buf();

    let mut movie: SwfMovieData = movie_from_path(&entry_path, None)
        .map_err(|e| format!("failed to parse SWF: {e}"))?;
    if let Some(vars) = c_str_opt(cfg.flashvars) {
        movie.append_parameters(parse_flashvars(&vars));
    }

    let stage_width = movie.width().to_pixels() as f32;
    let stage_height = movie.height().to_pixels() as f32;
    let frame_rate = movie.frame_rate().to_f32();

    let vw = if cfg.viewport_width > 0 {
        cfg.viewport_width
    } else {
        (stage_width.round() as u32).max(1)
    };
    let vh = if cfg.viewport_height > 0 {
        cfg.viewport_height
    } else {
        (stage_height.round() as u32).max(1)
    };
    let scale = if cfg.scale_factor.is_finite() && cfg.scale_factor > 0.0 {
        f64::from(cfg.scale_factor)
    } else {
        1.0
    };
    let sample_rate = if cfg.sample_rate > 0 {
        cfg.sample_rate
    } else {
        48000
    };
    let max_exec_ms = if cfg.max_exec_ms > 0 {
        u64::from(cfg.max_exec_ms)
    } else {
        15000
    };

    let renderer = create_offscreen_backend(vw, vh, cfg.prefer_software_gpu != 0)?;
    let max_texture_dimension_2d = renderer.descriptors().limits.max_texture_dimension_2d;
    let (audio_backend, audio_proxy, audio_playing) = PullAudioBackend::new(sample_rate);
    let executor = NullExecutor::new();
    let navigator = OfflineNavigatorBackend::new(root_dir.clone(), base_dir, &executor);
    let storage: Box<dyn StorageBackend> = match c_path_opt(cfg.save_dir) {
        Some(dir) => Box::new(DiskStorageBackend::new(dir)),
        None => Box::new(MemoryStorageBackend::new()),
    };

    let ui_state = Arc::new(SharedUiState {
        cursor: AtomicI32::new(ZFL_CURSOR_DEFAULT),
        mouse_visible: AtomicBool::new(true),
        missing_cjk_font: AtomicBool::new(false),
    });
    let cjk_path = c_path_opt(cfg.cjk_font_path);
    let condensed_path = c_path_opt(cfg.latin_condensed_font_path);
    let sans_path = c_path_opt(cfg.latin_sans_font_path);
    let ui_backend = ZoharUiBackend::new(
        Arc::clone(&ui_state),
        cjk_path.as_deref(),
        condensed_path.as_deref(),
        sans_path.as_deref(),
        &root_dir,
    );

    let quit_requested = Arc::new(AtomicBool::new(false));
    let fs_commands = Box::new(SafeFsCommandProvider {
        quit_requested: Arc::clone(&quit_requested),
    });

    let player = PlayerBuilder::new()
        .with_renderer(renderer)
        .with_audio(audio_backend)
        .with_video(SoftwareVideoBackend::new())
        .with_navigator(navigator)
        .with_storage(storage)
        .with_ui(ui_backend)
        .with_fs_commands(fs_commands)
        .with_max_execution_duration(Duration::from_millis(max_exec_ms))
        .with_viewport_dimensions(vw, vh, scale)
        .with_movie(movie)
        .with_autoplay(true)
        .build();

    /* Wire Flash's built-in generic device fonts (_sans, _serif, _typewriter, _ゴシック, etc.)
     * so Ruffle routes them through our ZoharUiBackend::load_device_font() / sort_device_fonts(). */
    {
        let mut p = player
            .lock()
            .map_err(|_| "Flash player mutex poisoned during initialization".to_owned())?;
        p.set_default_font(DefaultFont::Sans, vec!["_sans".to_owned()]);
        p.set_default_font(DefaultFont::Serif, vec!["_serif".to_owned()]);
        p.set_default_font(DefaultFont::Typewriter, vec!["_typewriter".to_owned()]);
        p.set_default_font(DefaultFont::JapaneseGothic, vec!["_ゴシック".to_owned()]);
        p.set_default_font(DefaultFont::JapaneseGothicMono, vec!["_等幅".to_owned()]);
        p.set_default_font(DefaultFont::JapaneseMincho, vec!["_明朝".to_owned()]);
    }

    Ok(ZflPlayer {
        state: Mutex::new(PlayerState {
            player,
            executor,
            viewport_width: vw,
            viewport_height: vh,
            scale_factor: scale,
            dirty: true,
        }),
        audio: audio_proxy,
        audio_playing,
        ui_state,
        quit_requested,
        stage_width,
        stage_height,
        frame_rate,
        max_texture_dimension_2d,
    })
}

fn map_sdl_scancode(sc: c_int) -> Option<KeyDescriptor> {
    let (physical, logical, location) = match sc {
        4 => (PhysicalKey::KeyA, LogicalKey::Character('a'), KeyLocation::Standard),
        5 => (PhysicalKey::KeyB, LogicalKey::Character('b'), KeyLocation::Standard),
        6 => (PhysicalKey::KeyC, LogicalKey::Character('c'), KeyLocation::Standard),
        7 => (PhysicalKey::KeyD, LogicalKey::Character('d'), KeyLocation::Standard),
        8 => (PhysicalKey::KeyE, LogicalKey::Character('e'), KeyLocation::Standard),
        9 => (PhysicalKey::KeyF, LogicalKey::Character('f'), KeyLocation::Standard),
        10 => (PhysicalKey::KeyG, LogicalKey::Character('g'), KeyLocation::Standard),
        11 => (PhysicalKey::KeyH, LogicalKey::Character('h'), KeyLocation::Standard),
        12 => (PhysicalKey::KeyI, LogicalKey::Character('i'), KeyLocation::Standard),
        13 => (PhysicalKey::KeyJ, LogicalKey::Character('j'), KeyLocation::Standard),
        14 => (PhysicalKey::KeyK, LogicalKey::Character('k'), KeyLocation::Standard),
        15 => (PhysicalKey::KeyL, LogicalKey::Character('l'), KeyLocation::Standard),
        16 => (PhysicalKey::KeyM, LogicalKey::Character('m'), KeyLocation::Standard),
        17 => (PhysicalKey::KeyN, LogicalKey::Character('n'), KeyLocation::Standard),
        18 => (PhysicalKey::KeyO, LogicalKey::Character('o'), KeyLocation::Standard),
        19 => (PhysicalKey::KeyP, LogicalKey::Character('p'), KeyLocation::Standard),
        20 => (PhysicalKey::KeyQ, LogicalKey::Character('q'), KeyLocation::Standard),
        21 => (PhysicalKey::KeyR, LogicalKey::Character('r'), KeyLocation::Standard),
        22 => (PhysicalKey::KeyS, LogicalKey::Character('s'), KeyLocation::Standard),
        23 => (PhysicalKey::KeyT, LogicalKey::Character('t'), KeyLocation::Standard),
        24 => (PhysicalKey::KeyU, LogicalKey::Character('u'), KeyLocation::Standard),
        25 => (PhysicalKey::KeyV, LogicalKey::Character('v'), KeyLocation::Standard),
        26 => (PhysicalKey::KeyW, LogicalKey::Character('w'), KeyLocation::Standard),
        27 => (PhysicalKey::KeyX, LogicalKey::Character('x'), KeyLocation::Standard),
        28 => (PhysicalKey::KeyY, LogicalKey::Character('y'), KeyLocation::Standard),
        29 => (PhysicalKey::KeyZ, LogicalKey::Character('z'), KeyLocation::Standard),
        30 => (PhysicalKey::Digit1, LogicalKey::Character('1'), KeyLocation::Standard),
        31 => (PhysicalKey::Digit2, LogicalKey::Character('2'), KeyLocation::Standard),
        32 => (PhysicalKey::Digit3, LogicalKey::Character('3'), KeyLocation::Standard),
        33 => (PhysicalKey::Digit4, LogicalKey::Character('4'), KeyLocation::Standard),
        34 => (PhysicalKey::Digit5, LogicalKey::Character('5'), KeyLocation::Standard),
        35 => (PhysicalKey::Digit6, LogicalKey::Character('6'), KeyLocation::Standard),
        36 => (PhysicalKey::Digit7, LogicalKey::Character('7'), KeyLocation::Standard),
        37 => (PhysicalKey::Digit8, LogicalKey::Character('8'), KeyLocation::Standard),
        38 => (PhysicalKey::Digit9, LogicalKey::Character('9'), KeyLocation::Standard),
        39 => (PhysicalKey::Digit0, LogicalKey::Character('0'), KeyLocation::Standard),
        40 => (PhysicalKey::Enter, LogicalKey::Named(NamedKey::Enter), KeyLocation::Standard),
        41 => (PhysicalKey::Escape, LogicalKey::Named(NamedKey::Escape), KeyLocation::Standard),
        42 => (PhysicalKey::Backspace, LogicalKey::Named(NamedKey::Backspace), KeyLocation::Standard),
        43 => (PhysicalKey::Tab, LogicalKey::Named(NamedKey::Tab), KeyLocation::Standard),
        44 => (PhysicalKey::Space, LogicalKey::Character(' '), KeyLocation::Standard),
        45 => (PhysicalKey::Minus, LogicalKey::Character('-'), KeyLocation::Standard),
        46 => (PhysicalKey::Equal, LogicalKey::Character('='), KeyLocation::Standard),
        47 => (PhysicalKey::BracketLeft, LogicalKey::Character('['), KeyLocation::Standard),
        48 => (PhysicalKey::BracketRight, LogicalKey::Character(']'), KeyLocation::Standard),
        49 | 50 => (PhysicalKey::Backslash, LogicalKey::Character('\\'), KeyLocation::Standard),
        51 => (PhysicalKey::Semicolon, LogicalKey::Character(';'), KeyLocation::Standard),
        52 => (PhysicalKey::Quote, LogicalKey::Character('\''), KeyLocation::Standard),
        53 => (PhysicalKey::Backquote, LogicalKey::Character('`'), KeyLocation::Standard),
        54 => (PhysicalKey::Comma, LogicalKey::Character(','), KeyLocation::Standard),
        55 => (PhysicalKey::Period, LogicalKey::Character('.'), KeyLocation::Standard),
        56 => (PhysicalKey::Slash, LogicalKey::Character('/'), KeyLocation::Standard),
        57 => (PhysicalKey::CapsLock, LogicalKey::Named(NamedKey::CapsLock), KeyLocation::Standard),
        58 => (PhysicalKey::F1, LogicalKey::Named(NamedKey::F1), KeyLocation::Standard),
        59 => (PhysicalKey::F2, LogicalKey::Named(NamedKey::F2), KeyLocation::Standard),
        60 => (PhysicalKey::F3, LogicalKey::Named(NamedKey::F3), KeyLocation::Standard),
        61 => (PhysicalKey::F4, LogicalKey::Named(NamedKey::F4), KeyLocation::Standard),
        62 => (PhysicalKey::F5, LogicalKey::Named(NamedKey::F5), KeyLocation::Standard),
        63 => (PhysicalKey::F6, LogicalKey::Named(NamedKey::F6), KeyLocation::Standard),
        64 => (PhysicalKey::F7, LogicalKey::Named(NamedKey::F7), KeyLocation::Standard),
        65 => (PhysicalKey::F8, LogicalKey::Named(NamedKey::F8), KeyLocation::Standard),
        66 => (PhysicalKey::F9, LogicalKey::Named(NamedKey::F9), KeyLocation::Standard),
        67 => (PhysicalKey::F10, LogicalKey::Named(NamedKey::F10), KeyLocation::Standard),
        68 => (PhysicalKey::F11, LogicalKey::Named(NamedKey::F11), KeyLocation::Standard),
        69 => (PhysicalKey::F12, LogicalKey::Named(NamedKey::F12), KeyLocation::Standard),
        70 => (PhysicalKey::PrintScreen, LogicalKey::Named(NamedKey::PrintScreen), KeyLocation::Standard),
        71 => (PhysicalKey::ScrollLock, LogicalKey::Named(NamedKey::ScrollLock), KeyLocation::Standard),
        72 => (PhysicalKey::Pause, LogicalKey::Named(NamedKey::Pause), KeyLocation::Standard),
        73 => (PhysicalKey::Insert, LogicalKey::Named(NamedKey::Insert), KeyLocation::Standard),
        74 => (PhysicalKey::Home, LogicalKey::Named(NamedKey::Home), KeyLocation::Standard),
        75 => (PhysicalKey::PageUp, LogicalKey::Named(NamedKey::PageUp), KeyLocation::Standard),
        76 => (PhysicalKey::Delete, LogicalKey::Named(NamedKey::Delete), KeyLocation::Standard),
        77 => (PhysicalKey::End, LogicalKey::Named(NamedKey::End), KeyLocation::Standard),
        78 => (PhysicalKey::PageDown, LogicalKey::Named(NamedKey::PageDown), KeyLocation::Standard),
        79 => (PhysicalKey::ArrowRight, LogicalKey::Named(NamedKey::ArrowRight), KeyLocation::Standard),
        80 => (PhysicalKey::ArrowLeft, LogicalKey::Named(NamedKey::ArrowLeft), KeyLocation::Standard),
        81 => (PhysicalKey::ArrowDown, LogicalKey::Named(NamedKey::ArrowDown), KeyLocation::Standard),
        82 => (PhysicalKey::ArrowUp, LogicalKey::Named(NamedKey::ArrowUp), KeyLocation::Standard),
        83 => (PhysicalKey::NumLock, LogicalKey::Named(NamedKey::NumLock), KeyLocation::Standard),
        84 => (PhysicalKey::NumpadDivide, LogicalKey::Character('/'), KeyLocation::Numpad),
        85 => (PhysicalKey::NumpadMultiply, LogicalKey::Character('*'), KeyLocation::Numpad),
        86 => (PhysicalKey::NumpadSubtract, LogicalKey::Character('-'), KeyLocation::Numpad),
        87 => (PhysicalKey::NumpadAdd, LogicalKey::Character('+'), KeyLocation::Numpad),
        88 => (PhysicalKey::NumpadEnter, LogicalKey::Named(NamedKey::Enter), KeyLocation::Numpad),
        89 => (PhysicalKey::Numpad1, LogicalKey::Character('1'), KeyLocation::Numpad),
        90 => (PhysicalKey::Numpad2, LogicalKey::Character('2'), KeyLocation::Numpad),
        91 => (PhysicalKey::Numpad3, LogicalKey::Character('3'), KeyLocation::Numpad),
        92 => (PhysicalKey::Numpad4, LogicalKey::Character('4'), KeyLocation::Numpad),
        93 => (PhysicalKey::Numpad5, LogicalKey::Character('5'), KeyLocation::Numpad),
        94 => (PhysicalKey::Numpad6, LogicalKey::Character('6'), KeyLocation::Numpad),
        95 => (PhysicalKey::Numpad7, LogicalKey::Character('7'), KeyLocation::Numpad),
        96 => (PhysicalKey::Numpad8, LogicalKey::Character('8'), KeyLocation::Numpad),
        97 => (PhysicalKey::Numpad9, LogicalKey::Character('9'), KeyLocation::Numpad),
        98 => (PhysicalKey::Numpad0, LogicalKey::Character('0'), KeyLocation::Numpad),
        99 => (PhysicalKey::NumpadDecimal, LogicalKey::Character('.'), KeyLocation::Numpad),
        224 => (PhysicalKey::ControlLeft, LogicalKey::Named(NamedKey::Control), KeyLocation::Left),
        225 => (PhysicalKey::ShiftLeft, LogicalKey::Named(NamedKey::Shift), KeyLocation::Left),
        226 => (PhysicalKey::AltLeft, LogicalKey::Named(NamedKey::Alt), KeyLocation::Left),
        228 => (PhysicalKey::ControlRight, LogicalKey::Named(NamedKey::Control), KeyLocation::Right),
        229 => (PhysicalKey::ShiftRight, LogicalKey::Named(NamedKey::Shift), KeyLocation::Right),
        230 => (PhysicalKey::AltRight, LogicalKey::Named(NamedKey::Alt), KeyLocation::Right),
        _ => return None,
    };
    Some(KeyDescriptor {
        physical_key: physical,
        logical_key: logical,
        key_location: location,
    })
}

fn text_control_for_key(key: KeyDescriptor) -> Option<TextControlCode> {
    match key.physical_key {
        PhysicalKey::Backspace => Some(TextControlCode::Backspace),
        PhysicalKey::Delete => Some(TextControlCode::Delete),
        PhysicalKey::Enter | PhysicalKey::NumpadEnter => Some(TextControlCode::Enter),
        PhysicalKey::ArrowLeft => Some(TextControlCode::MoveLeft),
        PhysicalKey::ArrowRight => Some(TextControlCode::MoveRight),
        PhysicalKey::Home => Some(TextControlCode::MoveLeftLine),
        PhysicalKey::End => Some(TextControlCode::MoveRightLine),
        _ => None,
    }
}

/* ---- Exported C ABI ---- */

#[unsafe(no_mangle)]
pub extern "C" fn zfl_interface_version() -> c_int {
    ZFL_INTERFACE_VERSION
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_create(
    config: *const ZflConfig,
    error_out: *mut c_char,
    error_size: usize,
) -> *mut ZflPlayer {
    if config.is_null() {
        write_error(error_out, error_size, "null config");
        return std::ptr::null_mut();
    }
    let res = catch_unwind(AssertUnwindSafe(|| {
        let cfg = unsafe { &*config };
        create_inner(cfg)
    }));
    match res {
        Ok(Ok(player)) => Box::into_raw(Box::new(player)),
        Ok(Err(msg)) => {
            write_error(error_out, error_size, &msg);
            std::ptr::null_mut()
        }
        Err(_) => {
            write_error(error_out, error_size, "panic during Flash initialization");
            std::ptr::null_mut()
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_destroy(player: *mut ZflPlayer) {
    if !player.is_null() {
        let _ = catch_unwind(AssertUnwindSafe(|| unsafe {
            drop(Box::from_raw(player));
        }));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_stage_size(
    player: *const ZflPlayer,
    out_width: *mut f32,
    out_height: *mut f32,
) {
    if player.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        if !out_width.is_null() {
            unsafe { *out_width = p.stage_width };
        }
        if !out_height.is_null() {
            unsafe { *out_height = p.stage_height };
        }
    }));
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_frame_rate(player: *const ZflPlayer) -> f32 {
    if player.is_null() {
        return 30.0;
    }
    catch_unwind(AssertUnwindSafe(|| unsafe { (*player).frame_rate })).unwrap_or(0.0)
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_set_viewport(
    player: *mut ZflPlayer,
    width: u32,
    height: u32,
    scale_factor: f32,
) {
    if player.is_null() || width == 0 || height == 0 {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        if width > p.max_texture_dimension_2d || height > p.max_texture_dimension_2d {
            return;
        }
        let Ok(mut st) = p.state.lock() else {
            return;
        };
        let scale = if scale_factor.is_finite() && scale_factor > 0.0 {
            f64::from(scale_factor)
        } else {
            1.0
        };
        if st.viewport_width == width
            && st.viewport_height == height
            && (st.scale_factor - scale).abs() < 1e-4
        {
            return;
        }
        st.viewport_width = width;
        st.viewport_height = height;
        st.scale_factor = scale;
        st.dirty = true;
        if let Ok(mut rp) = st.player.lock() {
            rp.set_viewport_dimensions(ruffle_render::backend::ViewportDimensions {
                width,
                height,
                scale_factor: scale,
            });
        }
    }));
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_tick(player: *mut ZflPlayer, dt_ms: f64) -> c_int {
    if player.is_null() {
        return 0;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        let Ok(mut st) = p.state.lock() else {
            return 0;
        };
        let clamped = if dt_ms.is_finite() {
            dt_ms.clamp(0.0, 250.0)
        } else {
            0.0
        };
        let mut needs = false;
        if let Ok(mut rp) = st.player.lock() {
            rp.tick(FloatDuration::from_millis(clamped));
            needs |= rp.needs_render();
        }
        st.executor.run();
        if let Ok(rp) = st.player.lock() {
            needs |= rp.needs_render();
        }
        if needs {
            st.dirty = true;
        }
        let mut flags = 0;
        if st.dirty {
            flags |= ZFL_TICK_DIRTY;
        }
        if p.quit_requested.load(Ordering::Relaxed) {
            flags |= ZFL_TICK_QUIT;
        }
        flags
    }))
    .unwrap_or(0)
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_render_rgba(
    player: *mut ZflPlayer,
    dst: *mut u8,
    dst_stride: u32,
    width: u32,
    height: u32,
    force: c_int,
) -> c_int {
    if player.is_null() || dst.is_null() || width == 0 || height == 0 {
        return -1;
    }
    let Some(row_bytes) = (width as usize).checked_mul(4) else {
        return -1;
    };
    let dst_stride_usize = dst_stride as usize;
    if dst_stride_usize < row_bytes {
        return -1;
    }
    let Some(total_bytes) = dst_stride_usize.checked_mul(height as usize) else {
        return -1;
    };
    if total_bytes > isize::MAX as usize {
        return -1;
    }

    catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        if width > p.max_texture_dimension_2d || height > p.max_texture_dimension_2d {
            return -1;
        }
        let Ok(mut st) = p.state.lock() else {
            return -1;
        };
        if st.viewport_width != width || st.viewport_height != height {
            st.viewport_width = width;
            st.viewport_height = height;
            st.dirty = true;
            if let Ok(mut rp) = st.player.lock() {
                rp.set_viewport_dimensions(ruffle_render::backend::ViewportDimensions {
                    width,
                    height,
                    scale_factor: st.scale_factor,
                });
            } else {
                return -1;
            }
        }
        if force == 0 && !st.dirty {
            return 0;
        }
        let Ok(mut rp) = st.player.lock() else {
            return -1;
        };
        rp.render();
        let Some(renderer) =
            <dyn Any>::downcast_mut::<WgpuRenderBackend<TextureTarget>>(rp.renderer_mut())
        else {
            return -1;
        };
        let target = renderer.target();
        if target.size.width != width || target.size.height != height {
            return -1;
        }
        let Some(buffer_info) = &target.buffer else {
            return -1;
        };
        let (buffer, dimensions) = buffer_info.buffer.inner();
        if dimensions.width != width as usize
            || dimensions.height != height as usize
            || dimensions.unpadded_bytes_per_row != row_bytes
        {
            return -1;
        }
        let copied = capture_image(
            renderer.device(),
            buffer,
            dimensions,
            None,
            |rgba, padded_bytes_per_row| {
                let padded = padded_bytes_per_row as usize;
                let Some(required_src) = padded.checked_mul(height as usize) else {
                    return false;
                };
                if padded < row_bytes || rgba.len() < required_src {
                    return false;
                }
                for y in 0..height as usize {
                    let src_off = y * padded;
                    let dst_off = y * dst_stride_usize;
                    let dst_row =
                        unsafe { std::slice::from_raw_parts_mut(dst.add(dst_off), row_bytes) };
                    dst_row.copy_from_slice(&rgba[src_off..src_off + row_bytes]);
                    ruffle_render::utils::unmultiply_alpha_rgba(dst_row);
                }
                true
            },
        );
        if !copied {
            return -1;
        }
        drop(rp);
        st.dirty = false;
        1
    }))
    .unwrap_or(-1)
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_audio_mix(player: *const ZflPlayer, dst_stereo: *mut i16, frames: u32) {
    if dst_stereo.is_null() || frames == 0 {
        return;
    }
    let Some(samples) = (frames as usize).checked_mul(2) else {
        return;
    };
    let Some(byte_len) = samples.checked_mul(std::mem::size_of::<i16>()) else {
        return;
    };
    if byte_len > isize::MAX as usize {
        return;
    }
    let slice = unsafe { std::slice::from_raw_parts_mut(dst_stereo, samples) };
    if player.is_null() {
        slice.fill(0);
        return;
    }
    let res = catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        if !p.audio_playing.load(Ordering::Relaxed) {
            slice.fill(0);
            return;
        }
        let mut chunk = [0.0f32; 512];
        for out_chunk in slice.chunks_mut(chunk.len()) {
            let fbuf = &mut chunk[..out_chunk.len()];
            p.audio.mix::<f32>(fbuf);
            for (dst, &s) in out_chunk.iter_mut().zip(fbuf.iter()) {
                let clamped = if s.is_finite() {
                    s.clamp(-1.0, 1.0)
                } else {
                    0.0
                };
                *dst = (clamped * 32767.0).round() as i16;
            }
        }
    }));
    if res.is_err() {
        slice.fill(0);
    }
}

fn handle_player_event(player: *mut ZflPlayer, event: PlayerEvent) {
    if player.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        let Ok(mut st) = p.state.lock() else {
            return;
        };
        let needs = st
            .player
            .lock()
            .map(|mut rp| {
                rp.handle_event(event);
                rp.needs_render()
            })
            .unwrap_or(false);
        if needs {
            st.dirty = true;
        }
    }));
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_mouse_move(player: *mut ZflPlayer, x: f64, y: f64) {
    if !x.is_finite() || !y.is_finite() {
        return;
    }
    handle_player_event(player, PlayerEvent::MouseMove { x, y });
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_mouse_button(
    player: *mut ZflPlayer,
    button: c_int,
    down: c_int,
    x: f64,
    y: f64,
) {
    if !x.is_finite() || !y.is_finite() {
        return;
    }
    let btn = match button {
        1 => MouseButton::Left,
        2 => MouseButton::Middle,
        3 => MouseButton::Right,
        _ => return,
    };
    let event = if down != 0 {
        PlayerEvent::MouseDown {
            x,
            y,
            button: btn,
            index: None,
        }
    } else {
        PlayerEvent::MouseUp { x, y, button: btn }
    };
    handle_player_event(player, event);
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_mouse_leave(player: *mut ZflPlayer) {
    handle_player_event(player, PlayerEvent::MouseLeave);
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_mouse_wheel(player: *mut ZflPlayer, dx: f64, dy: f64) {
    if !dx.is_finite() || !dy.is_finite() {
        return;
    }
    handle_player_event(
        player,
        PlayerEvent::MouseWheel {
            delta: MouseWheelDelta::Lines(dy),
        },
    );
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_key_event(player: *mut ZflPlayer, sdl_scancode: c_int, down: c_int) {
    if player.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(key) = map_sdl_scancode(sdl_scancode) else {
            return;
        };
        let p = unsafe { &*player };
        let Ok(mut st) = p.state.lock() else {
            return;
        };
        let needs = st
            .player
            .lock()
            .map(|mut rp| {
                if down != 0 {
                    rp.handle_event(PlayerEvent::KeyDown { key });
                    if let Some(code) = text_control_for_key(key) {
                        rp.handle_event(PlayerEvent::TextControl { code });
                    }
                } else {
                    rp.handle_event(PlayerEvent::KeyUp { key });
                }
                rp.needs_render()
            })
            .unwrap_or(false);
        if needs {
            st.dirty = true;
        }
    }));
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_text_input(player: *mut ZflPlayer, utf8_text: *const c_char) {
    if player.is_null() || utf8_text.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Ok(text) = unsafe { CStr::from_ptr(utf8_text) }.to_str() else {
            return;
        };
        let p = unsafe { &*player };
        let Ok(mut st) = p.state.lock() else {
            return;
        };
        let needs = st
            .player
            .lock()
            .map(|mut rp| {
                for ch in text.chars() {
                    rp.handle_event(PlayerEvent::TextInput { codepoint: ch });
                }
                rp.needs_render()
            })
            .unwrap_or(false);
        if needs {
            st.dirty = true;
        }
    }));
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_focus(player: *mut ZflPlayer, focused: c_int) {
    let event = if focused != 0 {
        PlayerEvent::FocusGained
    } else {
        PlayerEvent::FocusLost
    };
    handle_player_event(player, event);
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_cursor(player: *const ZflPlayer) -> c_int {
    if player.is_null() {
        return ZFL_CURSOR_DEFAULT;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        p.ui_state.cursor.load(Ordering::Relaxed)
    }))
    .unwrap_or(ZFL_CURSOR_DEFAULT)
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_mouse_visible(player: *const ZflPlayer) -> c_int {
    if player.is_null() {
        return 1;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        i32::from(p.ui_state.mouse_visible.load(Ordering::Relaxed))
    }))
    .unwrap_or(1)
}

#[unsafe(no_mangle)]
pub extern "C" fn zfl_missing_cjk_font(player: *const ZflPlayer) -> c_int {
    if player.is_null() {
        return 0;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let p = unsafe { &*player };
        i32::from(p.ui_state.missing_cjk_font.load(Ordering::Relaxed))
    }))
    .unwrap_or(0)
}
