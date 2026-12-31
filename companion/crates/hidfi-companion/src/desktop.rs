//! The tray, menu and window on macOS and Windows (tray-icon, tao, wry).

use crate::{act, autostart, icons};
use hidfi_companion::menu::{self, Action, Icon};
use hidfi_companion::panel::{self, Click, Panel};
use hidfi_companion::service::{Cmd, Handle};
use hidfi_companion::store::{State, Store};
use hidfi_companion::window;
use std::time::{Duration, Instant};
use tao::event::{Event, WindowEvent};
use tao::event_loop::{ControlFlow, EventLoopBuilder};
use tray_icon::menu::{CheckMenuItem, IconMenuItem, Menu, MenuEvent, MenuItem, PredefinedMenuItem};
use tray_icon::{TrayIcon, TrayIconBuilder};

fn icon(kind: Icon) -> tray_icon::Icon {
    let (px, w, h) = icons::rgba(kind);
    tray_icon::Icon::from_rgba(px, w, h).expect("bundled icon")
}

/// The icon in the menu bar. macOS picks light or dark for each menu bar by what lies behind it, and may change its mind: so the
/// image is no picture but a way to draw one: the logo in the text colour of the moment, its light in its own colours on top.
#[cfg(target_os = "macos")]
fn drawn(
    (body, light): (&'static [u8], &'static [u8]),
    wide: f64,
    high: f64,
) -> Option<objc2::rc::Retained<objc2_app_kit::NSImage>> {
    use objc2::{runtime::Bool, AnyThread};
    use objc2_app_kit::{NSColor, NSCompositingOperation as Op, NSImage, NSRectFill};
    use objc2_foundation::{NSData, NSRect, NSSize};
    let load = |b: &[u8]| NSImage::initWithData(NSImage::alloc(), &NSData::with_bytes(b));
    let (body, light) = (load(body)?, load(light)?);
    let draw = block2::RcBlock::new(move |r: NSRect| {
        NSColor::labelColor().set();
        NSRectFill(r);
        let all = NSRect::default();
        body.drawInRect_fromRect_operation_fraction(r, all, Op::DestinationIn, 1.0);
        light.drawInRect_fromRect_operation_fraction(r, all, Op::SourceOver, 1.0);
        Bool::YES
    });
    let size = NSSize::new(wide, high);
    Some(NSImage::imageWithSize_flipped_drawingHandler(
        size, false, &draw,
    ))
}

#[cfg(target_os = "macos")]
fn show_icon(t: &TrayIcon, kind: Icon) {
    let made = objc2::MainThreadMarker::new().and_then(|mtm| {
        let button = t.ns_status_item()?.button(mtm)?;
        button.setImage(Some(&*drawn(icons::mac(kind), 22.0, 22.0)?));
        Some(())
    });
    if made.is_none() {
        let _ = t.set_icon(Some(icon(kind)));
    }
}

/// The pictures of the summary's lines, which are the menu's first ones, in the colour of its text.
#[cfg(target_os = "macos")]
fn picture(menu: &Menu, glance: &[menu::Glance]) {
    use tray_icon::menu::ContextMenu;
    // SAFETY: muda's own NSMenu, alive as long as `menu`; menus are built on the main thread only.
    let Some(ns) = (unsafe { menu.ns_menu().cast::<objc2_app_kit::NSMenu>().as_ref() }) else {
        return;
    };
    for (i, g) in glance.iter().enumerate() {
        if let (Some(it), Some(p)) = (
            ns.itemAtIndex(i as isize),
            drawn(icons::mac_device(g), 27.0, 18.0),
        ) {
            it.setImage(Some(&p));
        }
    }
}

#[cfg(not(target_os = "macos"))]
fn show_icon(t: &TrayIcon, kind: Icon) {
    let _ = t.set_icon(Some(icon(kind)));
}

/// The menu as built, with the ids that map back to actions.
struct Built {
    menu: Menu,
    actions: Vec<(tray_icon::menu::MenuId, Action)>,
    window: MenuItem,
    /// The summary's lines: each opens the window, too.
    glance: Vec<IconMenuItem>,
    login: CheckMenuItem,
    /// The sound switches, when this build can share sound.
    sound: Option<(CheckMenuItem, CheckMenuItem)>,
    other_ai: CheckMenuItem,
    quit: MenuItem,
}

fn build(m: &menu::Model, start_at_login: bool) -> Built {
    let menu = Menu::new();
    let mut glance = Vec::new();
    for g in &m.glance {
        let (px, w, h) = icons::device_rgba(g);
        let picture = tray_icon::menu::Icon::from_rgba(px, w, h).ok();
        // A name with "&" in it: one alone would mark a key
        let it = IconMenuItem::new(g.text.replace('&', "&&"), true, picture, None);
        let _ = menu.append(&it);
        glance.push(it);
    }
    #[cfg(target_os = "macos")]
    picture(&menu, &m.glance);
    if glance.is_empty() {
        let _ = menu.append(&MenuItem::new("HID-Fi Companion", false, None));
    }
    let _ = menu.append(&PredefinedMenuItem::separator());
    for l in &m.lines {
        let _ = menu.append(&MenuItem::new(l, false, None));
    }
    let _ = menu.append(&PredefinedMenuItem::separator());
    let window = MenuItem::new("Open HID-Fi Companion\u{2026}", true, None);
    let _ = menu.append(&window);
    let mut actions = Vec::new();
    if !m.actions.is_empty() {
        let _ = menu.append(&PredefinedMenuItem::separator());
    }
    for (label, a) in menu::tray_actions(m) {
        let it = MenuItem::new(label, true, None);
        actions.push((it.id().clone(), a.clone()));
        let _ = menu.append(&it);
    }
    let _ = menu.append(&PredefinedMenuItem::separator());
    let sound = menu::sound_switches(m).map(|(sys, mic)| {
        let s = CheckMenuItem::new("Share this computer's sound", true, sys, None);
        let k = CheckMenuItem::new("Share the microphone", true, mic, None);
        let _ = menu.append(&s);
        let _ = menu.append(&k);
        (s, k)
    });
    let other_ai = CheckMenuItem::new(menu::OTHER_AI, true, menu::other_ai(m), None);
    let _ = menu.append(&other_ai);
    let login = CheckMenuItem::new("Start at login", true, start_at_login, None);
    let _ = menu.append(&login);
    // Which version this is, where people look for it.
    let _ = menu.append(&MenuItem::new(
        format!("Version {}", hidfi_companion::handover::VERSION),
        false,
        None,
    ));
    let quit = MenuItem::new("Quit HID-Fi Companion", true, None);
    let _ = menu.append(&quit);
    Built {
        menu,
        actions,
        window,
        glance,
        login,
        sound,
        other_ai,
        quit,
    }
}

pub fn run(handle: Handle, mut state: State, store_for_settings: Store, first_run: bool) {
    // Woken only when something happens (a status change, a menu choice, a
    // click), never by a timer: instant to react, and asleep the rest of the time.
    let mut event_loop = EventLoopBuilder::<()>::with_user_event().build();
    let proxy = event_loop.create_proxy();
    #[cfg(target_os = "macos")]
    {
        use tao::platform::macos::{ActivationPolicy, EventLoopExtMacOS};
        // A menu-bar app: no Dock icon, no app switcher entry.
        event_loop.set_activation_policy(ActivationPolicy::Accessory);
    }
    let _ = &mut event_loop;

    let mut tray: Option<TrayIcon> = None;
    let mut built: Option<Built> = None;
    let mut shown: Option<menu::Model> = None;
    let (menu_tx, menu_rx) = std::sync::mpsc::channel::<MenuEvent>();
    {
        let wake = std::sync::Mutex::new(proxy.clone());
        let menu_tx = std::sync::Mutex::new(menu_tx);
        MenuEvent::set_event_handler(Some(move |e: MenuEvent| {
            let _ = menu_tx.lock().map(|t| t.send(e));
            let _ = wake.lock().map(|p| p.send_event(()));
        }));
    }
    {
        let wake = std::sync::Mutex::new(proxy.clone());
        handle.on_change(move || {
            let _ = wake.lock().map(|p| p.send_event(()));
        });
    }
    {
        // A newer copy asking to take over: quit like the menu's Quit.
        let wake = std::sync::Mutex::new(proxy.clone());
        hidfi_companion::handover::watch(store_for_settings.dir().to_path_buf(), move || {
            let _ = wake.lock().map(|p| p.send_event(()));
        });
    }
    {
        // D-56: the board types by this computer's keyboard layout; it is told each time that changes.
        let tx = handle.tx.clone();
        hidfi_keys::watch(move |l| {
            let _ = tx.send(Cmd::Layout(l.name, l.table));
        });
    }
    let (click_tx, click_rx) = std::sync::mpsc::channel::<Click>();
    // Recovery actions answer from their own thread; the page gets them here.
    let (rec_tx, rec_rx) = std::sync::mpsc::channel::<String>();
    let mut panel: Option<Panel> = None;
    let mut in_dock = false; // macOS: the window open shows the app in the Dock (panel::dock)
                             // What the window shows now (its JSON): redrawn only when that changes.
    let mut drawn: Option<String> = None;
    let mut drawn_minis: Option<window::MinisKey> = None;
    // Something has changed since the last look. Many changes that come together are one look.
    let mut news = true;
    // The window comes forward by itself once per new thing to do.
    let mut auto = menu::AutoOpen::default();
    // `--window`: open the window at start (a person asking again, and tests).
    let mut want_open = first_run || std::env::args().any(|a| a == "--window");

    event_loop.run(move |event, target, flow| {
        *flow = ControlFlow::Wait;
        // Every movement of the mouse over the window is an event, too. Only what changes something is worth a look at everything.
        let look = match &event {
            Event::UserEvent(()) => {
                news = true;
                false
            }
            Event::MainEventsCleared => std::mem::take(&mut news),
            Event::NewEvents(tao::event::StartCause::Init) | Event::Reopen { .. } => true,
            Event::WindowEvent {
                window_id,
                event: WindowEvent::CloseRequested,
                ..
            } => panel.as_ref().is_some_and(|p| p.id() == *window_id),
            _ => false,
        };
        if !look {
            return;
        }
        let t0 = Instant::now();
        let what = format!("{event:?}").chars().take(60).collect::<String>();
        let view = handle
            .view
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .clone();
        match event {
            Event::NewEvents(tao::event::StartCause::Init) => {
                let m = menu::model(&view);
                let b = build(&m, state.start_at_login);
                let t = TrayIconBuilder::new()
                    .with_icon(icon(m.icon))
                    .with_tooltip(&m.tooltip)
                    .with_menu(Box::new(b.menu.clone()))
                    .build();
                match t {
                    Ok(t) => {
                        show_icon(&t, m.icon);
                        t.set_title(m.title.as_deref());
                        tray = Some(t);
                    }
                    Err(e) => log::error!("no tray icon: {e}"),
                }
                built = Some(b);
                shown = Some(m);
                log::info!("in the menu bar after {} ms", crate::since_start());
            }
            Event::WindowEvent {
                window_id,
                event: WindowEvent::CloseRequested,
                ..
            } if panel.as_ref().is_some_and(|p| p.id() == window_id) => {
                panel = None;
                drawn = None;
                handle.health.set_active(false);
                auto.dismissed(&view);
            }
            // macOS: the app opened again from Finder, Spotlight or Launchpad
            // while it runs - no second copy starts, the running one is told.
            Event::Reopen { .. } => want_open = true,
            _ => {}
        }
        if hidfi_companion::handover::show_requested() {
            want_open = true;
        }

        if hidfi_companion::handover::quit_requested() {
            let _ = handle.tx.send(Cmd::Quit);
            panel = None;
            tray = None;
            *flow = ControlFlow::Exit;
            return;
        }
        let mut act: Vec<Action> = Vec::new();
        while let Ok(ev) = menu_rx.try_recv() {
            let Some(b) = built.as_ref() else { continue };
            if ev.id == *b.quit.id() {
                let _ = handle.tx.send(Cmd::Quit);
                panel = None;
                tray = None;
                *flow = ControlFlow::Exit;
                return;
            }
            if ev.id == *b.window.id() || b.glance.iter().any(|g| ev.id == *g.id()) {
                want_open = true;
                continue;
            }
            if let Some((s, k)) = b.sound.as_ref() {
                if ev.id == *s.id() {
                    let _ = handle.tx.send(Cmd::Sound {
                        system: Some(s.is_checked()),
                        mic: None,
                    });
                    continue;
                }
                if ev.id == *k.id() {
                    let _ = handle.tx.send(Cmd::Sound {
                        system: None,
                        mic: Some(k.is_checked()),
                    });
                    continue;
                }
            }
            if ev.id == *b.other_ai.id() {
                let _ = handle.tx.send(Cmd::OtherAi(b.other_ai.is_checked()));
                continue;
            }
            if ev.id == *b.login.id() {
                state.start_at_login = b.login.is_checked();
                if let Err(e) = autostart::set(state.start_at_login) {
                    log::warn!("start at login: {e}");
                }
                let mut s = store_for_settings.state();
                s.start_at_login = state.start_at_login;
                let _ = store_for_settings.save_state(&s);
                continue;
            }
            if let Some((_, a)) = b.actions.iter().find(|(id, _)| *id == ev.id) {
                act.push(a.clone());
            }
        }
        while let Ok(c) = click_rx.try_recv() {
            match c {
                Click::Close => {
                    panel = None;
                    drawn = None;
                    handle.health.set_active(false);
                    auto.dismissed(&view);
                }
                Click::Copy(t) => act::copy(&t),
                Click::Rename { mac, name } => {
                    let _ = handle
                        .tx
                        .send(hidfi_companion::service::Cmd::Rename { mac, name });
                }
                Click::Mini(d) => {
                    if let Some(w) = &handle.minis {
                        w.act(d, |_| ()); // the view tells what became of it
                    }
                }
                Click::Pocket(on) => {
                    let _ = handle.tx.send(hidfi_companion::service::Cmd::Pocket(on));
                }
                // Only for a board in recovery mode now, that answered and is idle.
                Click::Recovery(m) => match &handle.recovery {
                    Some(w) if hidfi_companion::recovery::admit(&view.recovery, &m) => {
                        let (tx, wake) = (rec_tx.clone(), proxy.clone());
                        let asked = m.clone();
                        w.act(m.mac, m.op, move |r| {
                            let _ = tx.send(hidfi_companion::recovery::reply_json(&asked, &r));
                            let _ = wake.send_event(());
                        });
                    }
                    _ => log::info!("window: recovery for {} no longer applies", m.mac.hex()),
                },
                // By id, in the model of this moment: a button that is gone does nothing.
                Click::Action(id) => match window::model_without_minis(&view).action(&id) {
                    Some(a) => act.push(a.clone()),
                    None => log::info!("window: {id} no longer applies"),
                },
            }
        }
        for a in act {
            act::run(&handle, a);
        }
        while let Ok(j) = rec_rx.try_recv() {
            if let Some(p) = panel.as_ref() {
                p.rec_done(&j);
            }
        }

        // The window: opened when asked, or by itself when there is something
        // new to do that the menu bar alone would not show (always so on
        // Windows, which has no menu-bar text for the code).
        if auto.tick(&view) {
            want_open = true;
        }
        let m = menu::model(&view);
        if want_open {
            want_open = false;
            // The same call companion/tests/window_life.py drives on this OS.
            let was_open = panel.is_some();
            match panel::show(&mut panel, target, {
                let (tx, wake) = (click_tx.clone(), proxy.clone());
                move |c| {
                    let _ = tx.send(c);
                    let _ = wake.send_event(());
                }
            }) {
                Ok(p) if !was_open => {
                    p.render(&window::model(&view).json.to_string());
                    p.when_drawn(move || {
                        log::info!("the window was there after {} ms", t0.elapsed().as_millis())
                    });
                    drawn = None;
                    drawn_minis = Some(window::minis_key(&view));
                    handle.health.set_active(true);
                }
                Ok(_) => {}
                Err(e) => log::warn!("window: {e}"),
            }
        }

        // Every way the window opens or closes above ends here.
        panel::dock(target, panel.is_some(), &mut in_dock);

        // Redraw only when what is shown has changed.
        if shown.as_ref() != Some(&m) {
            if let Some(t) = tray.as_ref() {
                if shown.as_ref().map(|s| s.icon) != Some(m.icon) {
                    show_icon(t, m.icon);
                }
                t.set_title(m.title.as_deref());
                let _ = t.set_tooltip(Some(&m.tooltip));
                let b = build(&m, state.start_at_login);
                t.set_menu(Some(Box::new(b.menu.clone())));
                built = Some(b);
            }
            shown = Some(m);
        }
        if let Some(p) = panel.as_ref() {
            let (j, key) = (
                window::model_without_minis(&view).json,
                window::minis_key(&view),
            );
            let minis = drawn_minis.as_ref() != Some(&key);
            let text = j.to_string();
            if minis {
                p.render(&window::model(&view).json.to_string());
                (drawn, drawn_minis) = (Some(text), Some(key));
            } else if drawn.as_deref() != Some(text.as_str()) {
                p.render(&text);
                drawn = Some(text);
            }
        }
        // The main thread must never be busy long: everything on screen waits on it.
        let took = t0.elapsed();
        if took > Duration::from_millis(100) {
            log::warn!("window busy for {} ms on {what}", took.as_millis());
        }
    });
}
