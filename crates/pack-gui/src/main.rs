#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::{ffi::OsStr, os::windows::ffi::OsStrExt};

use pack_core::architecture_status;
use windows::{
    core::{w, PCWSTR, Result},
    Win32::{
        Foundation::{HINSTANCE, HWND, LPARAM, LRESULT, WPARAM},
        System::LibraryLoader::GetModuleHandleW,
        UI::WindowsAndMessaging::{
            CreateWindowExW, DefWindowProcW, DispatchMessageW, GetMessageW, LoadCursorW,
            PostQuitMessage, RegisterClassW, SetWindowTextW, ShowWindow, TranslateMessage,
            CS_HREDRAW, CS_VREDRAW, CW_USEDEFAULT, HMENU, IDC_ARROW, MSG, SW_SHOW,
            WINDOW_EX_STYLE, WM_DESTROY, WNDCLASSW, WS_CHILD, WS_OVERLAPPEDWINDOW, WS_VISIBLE,
        },
    },
};

const STATUS_CONTROL_ID: isize = 1001;

fn to_wide(value: &str) -> Vec<u16> {
    OsStr::new(value).encode_wide().chain(Some(0)).collect()
}

unsafe extern "system" fn window_proc(
    hwnd: HWND,
    message: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    match message {
        WM_DESTROY => {
            PostQuitMessage(0);
            LRESULT(0)
        }
        _ => DefWindowProcW(hwnd, message, wparam, lparam),
    }
}

fn run() -> Result<()> {
    let instance: HINSTANCE = unsafe { GetModuleHandleW(None)?.into() };
    let class_name = w!("SindrePackGuiWindow");

    let class = WNDCLASSW {
        hCursor: unsafe { LoadCursorW(None, IDC_ARROW)? },
        hInstance: instance,
        lpszClassName: class_name,
        lpfnWndProc: Some(window_proc),
        style: CS_HREDRAW | CS_VREDRAW,
        ..Default::default()
    };
    unsafe { RegisterClassW(&class) };

    let window = unsafe {
        CreateWindowExW(
            WINDOW_EX_STYLE::default(),
            class_name,
            w!("Sindre Pack"),
            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            720,
            240,
            None,
            None,
            instance,
            None,
        )?
    };

    let status = unsafe {
        CreateWindowExW(
            WINDOW_EX_STYLE::default(),
            w!("STATIC"),
            w!(""),
            WS_CHILD | WS_VISIBLE,
            20,
            20,
            660,
            120,
            Some(window),
            Some(HMENU(STATUS_CONTROL_ID)),
            instance,
            None,
        )?
    };

    let status_text = format!(
        "{}\r\n\r\nNative Win32 shell loaded. No pack operation is enabled.",
        architecture_status()
    );
    let status_wide = to_wide(&status_text);
    unsafe {
        SetWindowTextW(status, PCWSTR(status_wide.as_ptr()));
        ShowWindow(window, SW_SHOW);
    }

    let mut message = MSG::default();
    while unsafe { GetMessageW(&mut message, None, 0, 0).into() } {
        unsafe {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    Ok(())
}

fn main() -> Result<()> {
    run()
}

