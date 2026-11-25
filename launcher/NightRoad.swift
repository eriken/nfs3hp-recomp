import SwiftUI

struct NightRoad: View {
    var body: some View {
        Canvas { context, size in
            func point(_ x: CGFloat, _ y: CGFloat) -> CGPoint {
                CGPoint(x: x * size.width, y: y * size.height)
            }

            func shape(_ points: [(CGFloat, CGFloat)]) -> Path {
                Path { path in
                    path.addLines(points.map { point($0.0, $0.1) })
                    path.closeSubpath()
                }
            }

            let sky = Path(CGRect(origin: .zero, size: size))
            context.fill(sky, with: .linearGradient(
                Gradient(stops: [
                    .init(color: Color(red: 0.035, green: 0.08, blue: 0.15), location: 0),
                    .init(color: Color(red: 0.15, green: 0.29, blue: 0.37), location: 0.51),
                    .init(color: Color(red: 0.03, green: 0.06, blue: 0.10), location: 1)
                ]), startPoint: .zero, endPoint: point(0, 1)
            ))
            context.fill(sky, with: .radialGradient(
                Gradient(colors: [Color(red: 0.97, green: 0.49, blue: 0.31).opacity(0.42), .clear]),
                center: point(0.79, 0.48), startRadius: 0, endRadius: size.width * 0.32
            ))
            context.fill(shape([(0, 0.54), (0.41, 0.43), (0.52, 0.39), (0.62, 0.48),
                                (0.71, 0.45), (0.77, 0.48), (0.94, 0.35), (1, 0.42),
                                (1, 1), (0, 1)]),
                         with: .color(Color(red: 0.07, green: 0.15, blue: 0.21)))
            context.fill(shape([(0, 0.61), (0.46, 0.56), (0.63, 0.52), (0.77, 0.5),
                                (0.94, 0.45), (1, 0.48), (1, 1), (0, 1)]),
                         with: .color(Color(red: 0.035, green: 0.08, blue: 0.12)))

            let road = shape([(0.765, 0.50), (0.795, 0.50), (0.826, 0.57), (0.88, 0.68),
                              (1.16, 1), (0.40, 1), (0.72, 0.63), (0.76, 0.54)])
            context.fill(road, with: .linearGradient(
                Gradient(colors: [Color(red: 0.16, green: 0.23, blue: 0.29),
                                  Color(red: 0.055, green: 0.09, blue: 0.15)]),
                startPoint: point(0, 0.50), endPoint: point(0, 1)
            ))
            let amber = Color(red: 1, green: 0.68, blue: 0.35)
            context.fill(shape([(0.767, 0.503), (0.771, 0.503), (0.726, 0.635), (0.438, 1),
                                (0.411, 1), (0.72, 0.63)]), with: .color(amber.opacity(0.73)))
            context.fill(shape([(0.79, 0.503), (0.793, 0.503), (0.852, 0.647), (1.14, 1),
                                (1.11, 1), (0.844, 0.65)]), with: .color(amber.opacity(0.73)))
            let laneDashes: [[(CGFloat, CGFloat)]] = [
                [(0.779, 0.525), (0.781, 0.525), (0.781, 0.535), (0.778, 0.535)],
                [(0.777, 0.554), (0.781, 0.554), (0.780, 0.578), (0.774, 0.578)],
                [(0.773, 0.61), (0.779, 0.61), (0.78, 0.655), (0.77, 0.655)],
                [(0.766, 0.705), (0.78, 0.705), (0.78, 0.778), (0.757, 0.778)],
                [(0.750, 0.874), (0.78, 0.874), (0.781, 1), (0.727, 1)]
            ]
            for dash in laneDashes {
                context.fill(shape(dash), with: .color(Color.white.opacity(0.69)))
            }
        }
    }
}
