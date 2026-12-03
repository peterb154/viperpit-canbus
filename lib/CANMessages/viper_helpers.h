/**
 * @file viper_helpers.h
 *
 * Helper macros for working with DBC-generated viper.h code.
 * Provides type-safe, IntelliSense-friendly field pointer access.
 */

#ifndef VIPER_HELPERS_H
#define VIPER_HELPERS_H

#include <stdint.h>

/**
 * @brief Macro for passing DBC struct field pointers with IntelliSense support
 *
 * Usage:
 *   viper_cnsl_rt_lighting_t msg;
 *   uint8_t* field_ptr = VIPER_FIELD(msg, lt_pri_consoles_cw);
 *   *field_ptr = 1;  // Set field value
 *
 * Benefits:
 *   - Full IntelliSense autocomplete for field names
 *   - Compile-time type checking (catches typos)
 *   - Refactoring-friendly (rename in DBC → regenerate → compiler errors)
 */
#define VIPER_FIELD(struct_var, field_name) &struct_var.field_name

#endif // VIPER_HELPERS_H
