.PHONY: help test test-unit test-integration test-verbose lint lint-fix format check sync clean validate-routing

help:
	@echo "Available commands:"
	@echo "  make test              - Run all tests"
	@echo "  make test-unit         - Run only unit tests"
	@echo "  make test-integration  - Run only integration tests"
	@echo "  make test-verbose      - Run tests with verbose output"
	@echo "  make lint              - Run ruff linting (check only)"
	@echo "  make lint-fix          - Run ruff linting with auto-fix"
	@echo "  make format            - Format code with ruff"
	@echo "  make check             - Run tests + linting (CI check)"
	@echo "  make validate-routing  - Validate switch routing against DBC"
	@echo "  make sync              - Install/sync dependencies"
	@echo "  make clean             - Clean Python cache files"

test:
	uv run pytest

test-unit:
	uv run pytest -m unit

test-integration:
	uv run pytest -m integration

test-verbose:
	uv run pytest -vv

lint:
	uv run ruff check collector/

lint-fix:
	uv run ruff check collector/ --fix

format:
	uv run ruff format collector/

check: lint test

sync:
	uv sync

validate-routing:
	uv run python scripts/validate_switch_routing.py

clean:
	find . -type d -name "__pycache__" -exec rm -rf {} + 2>/dev/null || true
	find . -type d -name ".pytest_cache" -exec rm -rf {} + 2>/dev/null || true
	find . -type d -name "*.egg-info" -exec rm -rf {} + 2>/dev/null || true
	find . -type f -name "*.pyc" -delete 2>/dev/null || true
