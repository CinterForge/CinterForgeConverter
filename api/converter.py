#!/usr/bin/env python3
"""Compatibility import path for the canonical ConverterAPI implementation.

Do not duplicate the WSGI routes or search/Blockify logic here.
"""
from __future__ import annotations
import ConverterAPI as _canonical


def __getattr__(name: str):
    return getattr(_canonical, name)


def application(environ, start_response):
    return _canonical.application(environ, start_response)
