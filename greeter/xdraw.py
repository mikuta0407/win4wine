"""Put cairo images on X drawables with python-xlib (no toolkit needed)."""
from Xlib import X, Xatom, error


def monitor_outputs(d, width, height):
    """Return active RandR output IDs and rectangles, with the primary first."""
    root = d.screen().root
    fallback = [(0, (0, 0, width, height))]
    if not d.has_extension('RANDR'):
        return fallback
    try:
        resources = root.xrandr_get_screen_resources_current()
        primary = root.xrandr_get_output_primary().output
        outputs = []
        rectangles = set()
        for output in sorted(resources.outputs, key=lambda output: output != primary):
            info = d.xrandr_get_output_info(output, resources.config_timestamp)
            if not info.crtc:
                continue
            crtc = d.xrandr_get_crtc_info(info.crtc, resources.config_timestamp)
            rect = (crtc.x, crtc.y, crtc.width, crtc.height)
            if crtc.width and crtc.height and rect not in rectangles:
                outputs.append((output, rect))
                rectangles.add(rect)
    except (AttributeError, error.XError):
        return fallback
    return outputs or fallback


def monitor_rectangles(d, width, height):
    return [rect for _, rect in monitor_outputs(d, width, height)]


def pixmap(d, surface):
    """A server pixmap holding SURFACE (cairo RGB24/ARGB32, 32 bits per pixel)."""
    screen = d.screen()
    width, height = surface.get_width(), surface.get_height()
    result = screen.root.create_pixmap(width, height, screen.root_depth)
    gc = result.create_gc()
    surface.flush()
    data, stride = bytes(surface.get_data()), surface.get_stride()
    # Keep each PutImage request well under the server's request size.
    rows = max(1, 200000 // stride)
    for y in range(0, height, rows):
        count = min(rows, height - y)
        result.put_image(gc, 0, y, width, count, X.ZPixmap, screen.root_depth, 0,
                         data[y * stride:(y + count) * stride])
    gc.free()
    return result


def power_frame(d, dialog_file, width, height):
    """Draw the shutdown dialog over black on each active output."""
    import cairo

    try:
        dialog = cairo.ImageSurface.create_from_png(dialog_file)
    except (OSError, cairo.Error):
        return None
    surface = cairo.ImageSurface(cairo.FORMAT_RGB24, width, height)
    cr = cairo.Context(surface)
    for x, y, w, h in reversed(monitor_rectangles(d, width, height)):
        left = x + (w - dialog.get_width()) // 2
        top = y + max(0, (h - dialog.get_height()) // 3)
        cr.set_source_surface(dialog, left, top)
        cr.rectangle(x, y, w, h)
        cr.fill()
    return pixmap(d, surface)


def set_root_background(d, surface):
    """Leave SURFACE as the root window's background after this client exits.

    The display manager keeps the X server for the session, so the screen shows
    this image instead of black until the session draws. The previous image set
    this way is freed first, as Esetroot does."""
    root = d.screen().root
    property = d.intern_atom('ESETROOT_PMAP_ID')
    previous = root.get_full_property(property, Xatom.PIXMAP)
    if previous and previous.value:
        try:
            d.kill_client(previous.value[0])
        except Exception:
            pass
    image = pixmap(d, surface)
    root.change_attributes(background_pixmap=image)
    root.clear_area()
    for name in ('_XROOTPMAP_ID', 'ESETROOT_PMAP_ID'):
        root.change_property(d.intern_atom(name), Xatom.PIXMAP, 32, [image.id])
    d.set_close_down_mode(X.RetainPermanent)
    d.sync()
