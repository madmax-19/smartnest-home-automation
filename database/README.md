# Database setup (Supabase)

Run these files in the Supabase SQL Editor, in this order. Each one is safe to run again.

| Order | File | What it does |
|---|---|---|
| 1 | `01_base_tables.sql` | Creates the tables and the starting rows. Skip it if your project already works. |
| 2 | `02_heartbeat.sql` | Heartbeat table for the online / offline status |
| 3 | `03_gate_states.sql` | Allows the gate state "stopped" |
| 4 | `04_gate_speed.sql` | Gate speed slider |
| 5 | `05_fan_speed.sql` | Bedroom fan speed |
| 6 | `06_door_and_kitchen_fan.sql` | Main door servo and the kitchen fan |
| 7 | `07_roles.sql` | Roles (admin, guest, device) and the security rules |
| 8 | `08_operator_role.sql` | Operator role, and locks admin accounts |
| 9 | `09_offline_override.sql` | Offline test mode for ONE chosen admin. Edit the email in the file first |

After running 7, open Authentication > Users and check the ESP32's account. Make it **device** (or leave it admin).
