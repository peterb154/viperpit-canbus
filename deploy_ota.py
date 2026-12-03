#!/usr/bin/env python3
"""
BMS OTA Deployment Script

Deploys firmware to all ESP32 boards in the BMS system via OTA.
Supports parallel deployment and status monitoring.

Usage:
    uv run deploy_ota.py          # Parallel deployment (default)
    uv run deploy_ota.py -s       # Sequential deployment
    uv run deploy_ota.py --help   # Show help
"""

import subprocess
import sys
import time
import threading
from concurrent.futures import ThreadPoolExecutor, as_completed

# BMS Board Configuration
# Format: (environment_name, hostname, description)
BMS_BOARDS = [
    ("cnsl-rt-light-air-ota", "viper-cnsl-rt-light-air.local", "Lighting & Air Panel (ESP32-S3)"),
    ("cnsl-rt-snsr-hud-ota", "viper-cnsl-rt-snsr-hud.local", "Sensor & HUD Panel (ESP32-S3)"),
    ("cnsl-rt-ice-avionics-ota", "viper-cnsl-rt-ice-avionics.local", "Ice & Avionics Panel (ESP32-S3)"),
    ("cnsl-rt-ky58-oxy-ota", "viper-cnsl-rt-ky58-oxy.local", "KY58 & Oxygen Panel (ESP32-S3)"),
    ("cnsl-rt-caution-ota", "viper-cnsl-rt-caution.local", "Caution Panel (ESP32-S3)"),
    ("fuel-totalizer-ota", "viper-fuel-totalizer.local", "Fuel Totalizer (ESP32-S3)"),
    ("pfl-ota", "viper-pfl.local", "PFL Display (ESP32-S3)"),
    ("hydraulic-ota", "viper-hydraulic.local", "Hydraulic Pressure Gauges (ESP32-S3)"),
    ("epu-fuel-ota", "viper-epu-fuel.local", "EPU Fuel Gauge (ESP32-S3)"),
    # Master goes LAST: it carries collector traffic to the whole CAN bus,
    # and it is the one board that is trivially USB-recoverable (COM17).
    ("master-ota", "viper-master.local", "Master Controller (ESP32-S3)"),
]

class Colors:
    """ANSI color codes for terminal output"""
    GREEN = '\033[92m'
    RED = '\033[91m'
    YELLOW = '\033[93m'
    BLUE = '\033[94m'
    MAGENTA = '\033[95m'
    CYAN = '\033[96m'
    WHITE = '\033[97m'
    BOLD = '\033[1m'
    UNDERLINE = '\033[4m'
    END = '\033[0m'

def print_header():
    """Print deployment header"""
    print(f"\n{Colors.BOLD}{Colors.CYAN}{'='*60}{Colors.END}")
    print(f"{Colors.BOLD}{Colors.CYAN}BMS OTA Deployment Tool{Colors.END}")
    print(f"{Colors.BOLD}{Colors.CYAN}{'='*60}{Colors.END}")
    print(f"{Colors.WHITE}Deploying to {len(BMS_BOARDS)} boards:{Colors.END}")
    for env, hostname, desc in BMS_BOARDS:
        print(f"  {Colors.YELLOW}*{Colors.END} {desc} ({Colors.CYAN}{hostname}{Colors.END})")
    print()

def deploy_board(env_name, hostname, description):
    """
    Deploy firmware to a single board via OTA
    Returns: (success, env_name, hostname, description, output, duration)
    """
    start_time = time.time()
    
    try:
        print(f"{Colors.BLUE}[{env_name}]{Colors.END} Starting deployment to {hostname}...")
        
        # Run platformio upload command
        cmd = ["pio", "run", "-e", env_name, "-t", "upload"]
        result = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            timeout=300  # 5 minute timeout
        )
        
        duration = time.time() - start_time
        
        if result.returncode == 0:
            print(f"{Colors.GREEN}[{env_name}]{Colors.END} OK Deploy successful ({duration:.1f}s)")
            return (True, env_name, hostname, description, result.stdout, duration)
        else:
            print(f"{Colors.RED}[{env_name}]{Colors.END} FAIL Deploy failed ({duration:.1f}s)")
            return (False, env_name, hostname, description, result.stderr, duration)

    except subprocess.TimeoutExpired:
        duration = time.time() - start_time
        print(f"{Colors.RED}[{env_name}]{Colors.END} TIMEOUT Deploy timeout ({duration:.1f}s)")
        return (False, env_name, hostname, description, "Timeout after 5 minutes", duration)

    except Exception as e:
        duration = time.time() - start_time
        print(f"{Colors.RED}[{env_name}]{Colors.END} ERROR Deploy error: {e}")
        return (False, env_name, hostname, description, str(e), duration)

def deploy_parallel():
    """Deploy to all boards in parallel"""
    print(f"{Colors.BOLD}Starting parallel deployment...{Colors.END}\n")
    
    successful_deployments = []
    failed_deployments = []
    
    # Use ThreadPoolExecutor for parallel deployment
    with ThreadPoolExecutor(max_workers=4) as executor:
        # Submit all deployment tasks
        future_to_board = {
            executor.submit(deploy_board, env, hostname, desc): (env, hostname, desc)
            for env, hostname, desc in BMS_BOARDS
        }
        
        # Collect results as they complete
        for future in as_completed(future_to_board):
            success, env_name, hostname, description, output, duration = future.result()
            
            if success:
                successful_deployments.append((env_name, hostname, description, duration))
            else:
                failed_deployments.append((env_name, hostname, description, output))
    
    return successful_deployments, failed_deployments

def deploy_sequential():
    """Deploy to boards one at a time"""
    print(f"{Colors.BOLD}Starting sequential deployment...{Colors.END}\n")
    
    successful_deployments = []
    failed_deployments = []
    
    for env, hostname, desc in BMS_BOARDS:
        success, env_name, hostname, description, output, duration = deploy_board(env, hostname, desc)
        
        if success:
            successful_deployments.append((env_name, hostname, description, duration))
        else:
            failed_deployments.append((env_name, hostname, description, output))
            
        # Small delay between sequential deployments
        if env != BMS_BOARDS[-1][0]:  # Not the last board
            time.sleep(2)
    
    return successful_deployments, failed_deployments

def print_summary(successful, failed, total_time):
    """Print deployment summary"""
    print(f"\n{Colors.BOLD}{Colors.CYAN}Deployment Summary{Colors.END}")
    print(f"{Colors.CYAN}{'='*40}{Colors.END}")
    
    if successful:
        print(f"{Colors.GREEN}OK Successful deployments ({len(successful)}):{Colors.END}")
        for env, hostname, desc, duration in successful:
            print(f"  {Colors.GREEN}+{Colors.END} {desc} ({Colors.CYAN}{hostname}{Colors.END}) - {duration:.1f}s")

    if failed:
        print(f"{Colors.RED}FAIL Failed deployments ({len(failed)}):{Colors.END}")
        for env, hostname, desc, error in failed:
            print(f"  {Colors.RED}-{Colors.END} {desc} ({Colors.CYAN}{hostname}{Colors.END})")
            if len(error) < 200:
                print(f"    Error: {Colors.RED}{error}{Colors.END}")
            else:
                print(f"    Error: {Colors.RED}{error[:200]}...{Colors.END}")
    
    success_rate = len(successful) / (len(successful) + len(failed)) * 100 if (successful or failed) else 0
    print(f"\n{Colors.BOLD}Total time: {total_time:.1f}s | Success rate: {success_rate:.1f}%{Colors.END}")

def main():
    """Main deployment function"""
    # Handle help
    if len(sys.argv) > 1 and sys.argv[1] in ["-h", "--help", "help"]:
        print(__doc__)
        return

    print_header()

    # Parse command line arguments
    parallel = True
    skip_prompt = False
    for arg in sys.argv[1:]:
        if arg in ["-s", "--sequential"]:
            parallel = False
        elif arg in ["-y", "--yes"]:
            skip_prompt = True

    if parallel:
        print(f"{Colors.MAGENTA}Mode: Parallel deployment (faster){Colors.END}")
    else:
        print(f"{Colors.MAGENTA}Mode: Sequential deployment (safer){Colors.END}")

    # Confirmation prompt (skip if -y flag provided)
    if not skip_prompt:
        try:
            response = input(f"\n{Colors.YELLOW}Continue with deployment? (y/N): {Colors.END}").strip().lower()
            if response not in ['y', 'yes']:
                print(f"{Colors.RED}Deployment cancelled.{Colors.END}")
                return
        except (KeyboardInterrupt, EOFError):
            print(f"\n{Colors.RED}Deployment cancelled.{Colors.END}")
            return
    
    # Start deployment
    start_time = time.time()
    
    if parallel:
        successful, failed = deploy_parallel()
    else:
        successful, failed = deploy_sequential()
    
    total_time = time.time() - start_time
    
    # Print results
    print_summary(successful, failed, total_time)
    
    # Exit code
    if failed:
        print(f"\n{Colors.RED}Some deployments failed. Check the errors above.{Colors.END}")
        sys.exit(1)
    else:
        print(f"\n{Colors.GREEN}All deployments successful!{Colors.END}")
        sys.exit(0)

if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print(f"\n{Colors.RED}Deployment interrupted by user.{Colors.END}")
        sys.exit(1)