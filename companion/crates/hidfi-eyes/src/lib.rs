//! What an AI agent needs from the computer the board is plugged into, as the Companion
//! will provide it. Ported from the proven Python prototype in `tools/agent/` - only parts
//! that were measured there (docs/AI_CONTROL_RESEARCH.md, docs/NIGHT_LOG.md).
//!
//! - [`shell`]: end markers, so a command typed by the board's keyboard has an exact end,
//!   output and exit status (zsh/bash/sh, PowerShell 5.1, cmd.exe - proven in the VM).
//! - [`causal`]: which OS change notifications the agent's own input caused (100%
//!   precision and recall at <= 50 ms in the measurement, with online live learning).

pub mod causal;
pub mod shell;
