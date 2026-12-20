"""MoltenHook Android-to-Desktop hook and command translation engine."""

from .engine import (
    Chain,
    ENGINE_VERSION,
    HookEngine,
    HookPriority,
    HookRecord,
    UnhookHandle,
    get_engine,
)
from .registry import CommandMapping, CommandRegistry, get_registry
from .translator import (
    TranslationEntry,
    TranslationReport,
    detect_android_plugin,
    translate_call,
    translate_class,
    translate_file,
    translate_source,
)

__version__ = ENGINE_VERSION

__all__ = [
    "ENGINE_VERSION",
    "__version__",
    "HookPriority",
    "HookRecord",
    "Chain",
    "UnhookHandle",
    "HookEngine",
    "get_engine",
    "CommandMapping",
    "CommandRegistry",
    "get_registry",
    "TranslationEntry",
    "TranslationReport",
    "translate_source",
    "translate_file",
    "detect_android_plugin",
    "translate_call",
    "translate_class",
]
