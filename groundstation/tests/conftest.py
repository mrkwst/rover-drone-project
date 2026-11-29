"""Zorg dat de modules in de bovenliggende map importeerbaar zijn."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
