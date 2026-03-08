#include "glDraw.h"

// Conserver le mode de matrice courant pour restauration correcte
static GLint s_prevMatrixMode = GL_MODELVIEW;

void GL::SetupOrtho()
{
	glPushAttrib(GL_ALL_ATTRIB_BITS);
	GLint viewport[4];
	glGetIntegerv(GL_VIEWPORT, viewport);
	glViewport(0, 0, viewport[2], viewport[3]);

	// Sauvegarder le mode courant puis pousser PROJECTION et MODELVIEW séparément
	glGetIntegerv(GL_MATRIX_MODE, &s_prevMatrixMode);

	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, viewport[2], viewport[3], 0, -1, 1);

	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	// Ne pas forcer les états avant que l'appelant ne décide
}
void GL::RestoreGL()
{
	// Restaurer MODELVIEW puis PROJECTION, puis le mode initial
	glMatrixMode(GL_MODELVIEW);
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
	glMatrixMode(s_prevMatrixMode);
}

void GL::drawRectangle(float x, float y, float width, float height)
{
	glBegin(GL_QUADS);
	glVertex2f(x, y);
	glVertex2f(x, y + height);
	glVertex2f(x + width, y + height);
	glVertex2f(x + width, y);
	glEnd();
}