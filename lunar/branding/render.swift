// Renders images to PNG with a transparent background (qlmanage, used for
// the app icon's blur filters, always paints white).
//   render.swift svg <in.svg> <out.png> <width> <height>
//   render.swift round <in.png> <out.png> <radius-fraction>
import AppKit

func save(_ rep: NSBitmapImageRep, _ path: String) {
  try! rep.representation(using: .png, properties: [:])!
    .write(to: URL(fileURLWithPath: path))
}

func canvas(_ w: Int, _ h: Int, _ draw: () -> Void) -> NSBitmapImageRep {
  let rep = NSBitmapImageRep(
    bitmapDataPlanes: nil, pixelsWide: w, pixelsHigh: h, bitsPerSample: 8,
    samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
    colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
  NSGraphicsContext.saveGraphicsState()
  NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
  NSGraphicsContext.current!.imageInterpolation = .high
  draw()
  NSGraphicsContext.restoreGraphicsState()
  return rep
}

let a = CommandLine.arguments
switch a[1] {
case "svg":
  let image = NSImage(contentsOfFile: a[2])!
  let w = Int(a[4])!, h = Int(a[5])!
  save(canvas(w, h) {
    image.draw(in: NSRect(x: 0, y: 0, width: w, height: h))
  }, a[3])
case "round":
  let image = NSImage(contentsOfFile: a[2])!
  let rep = image.representations[0]
  let w = rep.pixelsWide, h = rep.pixelsHigh
  let r = CGFloat(w) * CGFloat(Double(a[4])!)
  save(canvas(w, h) {
    NSBezierPath(roundedRect: NSRect(x: 0, y: 0, width: w, height: h),
                 xRadius: r, yRadius: r).addClip()
    image.draw(in: NSRect(x: 0, y: 0, width: w, height: h))
  }, a[3])
default:
  fatalError("unknown mode")
}
