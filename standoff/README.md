# DroidCANBridge standoff

A 3D-printable standoff that holds the board 6 mm above a 4 mm base, 10 mm tall overall. It can be
screwed down through two slots or stuck down with adhesive Velcro.

| File | Use |
|---|---|
| `DroidCANBridge_Standoff.stl` | Print (millimetres, base flat on the bed, no supports needed) |
| `DroidCANBridge_Standoff.step` | Exchange with other CAD tools |
| `DroidCANBridge_Standoff.f3d` | Fusion source, the parametric timeline. Edit this one, then re-export |

## Geometry

Model origin is the board's bottom-left corner, X right, Y towards the top edge, Z up.

- **Base:** 50 × 40 mm, the board outline, 4 mm thick, 3 mm corner radius.
- **Screw posts:** at the board's M3 holes, H1 (4.95, 4.65) and H2 (45.1, 35.6). They are 6.5 mm
  across, inside the 7 mm copper keep-out around each hole, and 6 mm tall. Each has a 2.5 mm pilot
  hole for an M3 self-tapping screw, 9 mm deep, so it stops 1 mm short of the bottom face.
- **Support posts:** 4.5 mm across, 6 mm tall, under the two corners without holes, at
  (2.75, 37.25) and (47.5, 2.25). They stop the board rocking when a WAGO lever is pressed and are
  placed to clear the J1 WAGO and J6 JST solder joints on the board's underside.
- **Mounting slots:** two, on the centre line at (15, 20) and (35, 20). Each is 3.4 mm wide with
  6 mm of travel (9.4 mm long), with a 6.5 mm wide, 2 mm deep recess from the top so pan-head M3 or
  #4 screw heads sit below the surface.
- **Velcro:** the underside is flat apart from the slots, leaving an 18 mm band above and below them
  along the full 50 mm length.

## Fitting

Screw the base down first: the board covers the slots once it is on. Then fix the board to the two
screw posts with M3 self-tapping screws.

Heat-set inserts don't fit: an M3 insert needs a hole about 4 mm across, which leaves too thin a
wall in a post kept inside the 7 mm keep-out.

If the board outline, the mounting holes or the parts near the corners move, update the standoff to
match.
