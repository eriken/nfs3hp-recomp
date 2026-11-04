import AppKit
let destination = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
try FileManager.default.createDirectory(at: destination, withIntermediateDirectories: true)
for size in [16,32,64,128,256,512,1024] {
    let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
    let transform = NSAffineTransform()
    transform.scaleX(by: CGFloat(size)/1024, yBy: CGFloat(size)/1024)
    transform.concat()
    let shape = NSBezierPath(roundedRect: NSRect(x:32,y:32,width:960,height:960), xRadius:210,yRadius:210)
    NSGradient(starting: NSColor(calibratedWhite:0.22,alpha:1), ending:NSColor(calibratedWhite:0.045,alpha:1))!.draw(in:shape, angle:-90)
    NSGraphicsContext.saveGraphicsState()
    shape.addClip()
    NSColor.systemRed.setFill(); NSBezierPath(rect:NSRect(x:32,y:807,width:960,height:125)).fill()
    NSColor.systemOrange.setFill(); NSBezierPath(rect:NSRect(x:32,y:787,width:960,height:20)).fill()
    for row in 0..<3 { for col in 0..<12 where (row+col)%2 == 0 {
        NSColor(calibratedWhite:0.82,alpha:0.15).setFill()
        NSBezierPath(rect:NSRect(x:CGFloat(32+col*80),y:CGFloat(32+row*80),width:80,height:80)).fill()
    }}
    NSGraphicsContext.restoreGraphicsState()
    func text(_ value:String,_ rect:NSRect,_ font:NSFont,_ color:NSColor) {
        let paragraph=NSMutableParagraphStyle();paragraph.alignment = .center
        (value as NSString).draw(in:rect,withAttributes:[.font:font,.foregroundColor:color,.paragraphStyle:paragraph])
    }
    text("NFS",NSRect(x:80,y:807,width:864,height:110),.systemFont(ofSize:85,weight:.black),.white)
    text("III",NSRect(x:80,y:260,width:864,height:530),.systemFont(ofSize:360,weight:.black),NSColor(calibratedWhite:0.95,alpha:1))
    NSColor.systemOrange.setFill();NSBezierPath(roundedRect:NSRect(x:325,y:160,width:374,height:135),xRadius:35,yRadius:35).fill()
    text("HP",NSRect(x:325,y:171,width:374,height:110),.systemFont(ofSize:90,weight:.heavy),.black)
    NSGraphicsContext.restoreGraphicsState()
    try bitmap.representation(using:.png,properties:[:])!.write(to:destination.appendingPathComponent("\(size).png"))
}
